package com.lineage_hide.module;

import android.content.Context;
import android.content.pm.ApplicationInfo;
import android.content.pm.PackageInfo;
import android.content.pm.PackageManager;
import android.content.pm.ProviderInfo;
import android.content.pm.Signature;
import android.os.Build;
import android.os.IBinder;
import android.os.Looper;
import android.os.Process;
import android.system.Os;

import java.io.ByteArrayInputStream;
import java.io.File;
import java.io.IOException;
import java.io.InputStream;
import java.nio.charset.StandardCharsets;
import java.security.cert.CertificateFactory;
import java.security.cert.X509Certificate;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.Collection;
import java.util.Enumeration;
import java.util.HashMap;
import java.util.List;
import java.util.Locale;
import java.util.Map;
import java.util.TreeSet;
import java.util.regex.Matcher;
import java.util.regex.Pattern;
import java.util.zip.ZipEntry;
import java.util.zip.ZipFile;

/**
 * Finds out from the device itself what belongs to the ROM. Run by the installer and by
 * boot-completed.sh as root:
 *
 * <pre>CLASSPATH=classes.dex app_process / com.lineage_hide.module.RomPackages NAME...</pre>
 *
 * <p>A package belongs to the ROM if it has one of its names, or if it was signed with the keys of
 * the ROM although its own name is neither one of Android's nor one that the vendor partition, whose
 * contents are the manufacturer's for the most part, uses, too. The latter needs a sign that this is no manufacturer's
 * build, whose keys all its apps would share: "--custom", or a package with one of the names.
 *
 * <p>The WebView never belongs to it, whoever built it: every app that shows web pages loads it.
 *
 * <p>Each NAME is one of the ROM, in lower case. "guess:NAME" is a guess, and so are the
 * organization in the ROM's certificate and the owner of a package that the properties of the build
 * name as well. A guess counts if the ROM's packages use it and Android itself does not. Prints one
 * "KIND&lt;TAB&gt;VALUE" per line:
 *
 * <ul>
 *   <li>name, signer: the names of the ROM, and the organization in its certificate
 *   <li>certificate: one of a system package that names this organization
 *   <li>word: a name of the ROM that is also an ordinary word, or a part of one
 *   <li>system: every system package
 *   <li>hidden, uid, path: a package that belongs to the ROM, also with its app ID, and where it lives
 *   <li>app_id: one that only packages of the ROM have
 *   <li>reader: a package of the ROM's build, or of Android, whose code asks for one of the ROM's
 *       properties or for the default ringtone, or that shares a process with such a package
 *   <li>own, needed: a file that one of these packages, or another app, cannot start without
 *   <li>service: one that is named after the ROM, or whose interface is
 *   <li>framework: the authority of one of the ROM's providers that the framework, which runs in
 *       every app, mentions
 *   <li>done: the last line; without it, the services may be incomplete
 * </ul>
 *
 * <p>"--check ID..." asks as one of the installed apps, whether it finds a package from standard
 * input. The IDs are those of the apps that may. Exits with 0 if the answer was filtered, 1 if it
 * was not, and 2 if there is no app to ask as: one that Android itself would not have stopped.
 */
final class RomPackages {
    private static final int UIDS_PER_USER = 100000;

    /** A hidden constant of PackageManager: system packages without their updates. */
    private static final int MATCH_FACTORY_ONLY = 0x00200000;

    private static final TreeSet<String> lines = new TreeSet<>();

    public static void main(String[] arguments) throws Exception {
        boolean check = arguments.length > 0 && arguments[0].equals("--check");
        List<String> hidden = check ? readLines() : null;
        // Services that log something ask for a looper.
        Looper.prepareMainLooper();
        Class<?> thread = Class.forName("android.app.ActivityThread");
        Object main = thread.getMethod("systemMain").invoke(null);
        PackageManager manager = ((Context) thread.getMethod("getSystemContext").invoke(main))
                .getPackageManager();
        if (check) System.exit(check(manager, hidden, Arrays.asList(arguments)));
        TreeSet<String> names = new TreeSet<>(Arrays.asList(arguments));
        TreeSet<String> words = new TreeSet<>();
        TreeSet<String> authorities = new TreeSet<>();
        List<ApplicationInfo> parts = new ArrayList<>();
        list(manager, names, words, authorities, parts);
        flush();
        try {
            searchFramework(authorities);
        } catch (IOException | RuntimeException | OutOfMemoryError e) {
            e.printStackTrace();
            for (String authority : authorities) print("framework", authority);
        }
        print("done", "framework");
        flush();
        try {
            searchApps(parts, names, words);
            print("done", "readers");
        } catch (IOException | RuntimeException | OutOfMemoryError e) {
            e.printStackTrace();
        }
        flush();
        // Last, because it asks other processes, and one of them may hang.
        listServices(names, words);
        print("done", "services");
        flush();
        System.exit(0);
    }

    private static void flush() {
        StringBuilder out = new StringBuilder();
        for (String line : lines) out.append(line).append('\n');
        lines.clear();
        System.out.print(out);
        System.out.flush();
    }

    private static int check(PackageManager manager, List<String> hidden, List<String> exempt)
            throws Exception {
        List<PackageInfo> packages = manager.getInstalledPackages(0);
        hidden.retainAll(namesOf(packages));
        for (PackageInfo info : packages) {
            if (info.applicationInfo == null || hidden.isEmpty()) continue;
            int uid = info.applicationInfo.uid;
            int id = uid % UIDS_PER_USER;
            if (id < Process.FIRST_APPLICATION_UID || exempt.contains(String.valueOf(id))
                    || !mayFind(manager, info, hidden)) continue;
            Os.setuid(uid);
            List<String> visible = namesOf(manager.getInstalledPackages(0));
            // An empty answer proves nothing.
            if (visible.isEmpty()) return 2;
            visible.retainAll(hidden);
            return visible.isEmpty() ? 0 : 1;
        }
        return 2;
    }

    /** Whether Android lets an app see at least one of the packages. */
    private static boolean mayFind(PackageManager manager, PackageInfo app, List<String> packages)
            throws PackageManager.NameNotFoundException {
        try {
            for (boolean may : manager.canPackageQuery(
                    app.packageName, packages.toArray(new String[0]))) {
                if (may) return true;
            }
            return false;
        } catch (NoSuchMethodError e) {
            // Before Android 14: these apps see all packages.
            return app.applicationInfo.targetSdkVersion < 30 || manager.checkPermission(
                    "android.permission.QUERY_ALL_PACKAGES", app.packageName)
                    == PackageManager.PERMISSION_GRANTED;
        }
    }

    private static List<String> namesOf(List<PackageInfo> packages) {
        List<String> names = new ArrayList<>();
        for (PackageInfo info : packages) names.add(info.packageName);
        return names;
    }

    private static List<String> readLines() throws IOException {
        List<String> read = new ArrayList<>();
        try (java.util.Scanner scanner = new java.util.Scanner(System.in, "UTF-8")) {
            while (scanner.hasNextLine()) read.add(scanner.nextLine());
        }
        return read;
    }

    private static void list(PackageManager manager, Collection<String> names,
            Collection<String> words, Collection<String> authorities,
            List<ApplicationInfo> parts) throws Exception {
        List<PackageInfo> packages = manager.getInstalledPackages(PackageManager.GET_SIGNING_CERTIFICATES
                | PackageManager.GET_SHARED_LIBRARY_FILES | PackageManager.MATCH_UNINSTALLED_PACKAGES
                | PackageManager.MATCH_DISABLED_COMPONENTS);
        String rom = null;
        for (PackageInfo info : packages) {
            if (info.packageName.equals("android")) rom = signerOf(info);
        }
        String organization = organizationOf(rom);
        // What the ROM's packages call their owner: "pixelos" for net.pixelos.ota.
        Map<String, String> owners = new HashMap<>();
        boolean custom = names.remove("--custom");
        TreeSet<String> guesses = new TreeSet<>();
        for (String name : new ArrayList<>(names)) {
            if (!name.startsWith("guess:")) continue;
            names.remove(name);
            guesses.add(name.substring("guess:".length()));
        }
        for (PackageInfo info : packages) {
            if (!isSystem(info) || !isSignedLike(signerOf(info), rom, organization)) continue;
            String owner = ownerOf(info.packageName);
            if (owner != null) owners.put(info.packageName, owner);
            custom |= contains(info.packageName, names);
        }
        boolean named = custom && organization != null && isName(plain(organization));
        if (named) {
            print("signer", organization);
            guesses.add(organization);
        }
        for (String guess : guesses) addName(guess, names, words, packages, owners.values());
        if (custom) {
            // Files of the vendor partition mention the voltage of the battery, and a ROM that
            // builds this partition calls it "infinity_DEVICE".
            TreeSet<String> manufacturers = usedBy(owners.values(), VENDOR_FILES);
            manufacturers.removeAll(words);
            for (String owner : new ArrayList<>(manufacturers)) {
                // "ro.alpha.version" of AlphaDroid, for example.
                if (hasProperties(owner, BUILD_PROPERTIES) && !hasProperties(owner, VENDOR_FILES)) {
                    manufacturers.remove(owner);
                }
            }
            owners.values().removeAll(manufacturers);
            for (String owner : usedBy(owners.values(), BUILD_PROPERTIES)) {
                addName(owner, names, words, packages, owners.values());
            }
        } else {
            owners.clear();
        }
        for (String name : names) print("name", name);
        for (String word : words) print("word", word);

        // An update of a system app lives elsewhere; its original stays where it was.
        Map<String, String> originals = new HashMap<>();
        for (PackageInfo info : manager.getInstalledPackages(
                MATCH_FACTORY_ONLY | PackageManager.MATCH_UNINSTALLED_PACKAGES)) {
            if (info.applicationInfo != null) {
                originals.put(info.packageName, info.applicationInfo.sourceDir);
            }
        }

        TreeSet<String> webViews = webViewPackages();
        TreeSet<String> webViewFiles = new TreeSet<>();
        for (PackageInfo info : packages) {
            if (info.applicationInfo != null && webViews.contains(info.packageName)) {
                webViewFiles.addAll(filesOf(info.applicationInfo));
            }
        }
        TreeSet<Integer> hiddenIds = new TreeSet<>();
        TreeSet<Integer> otherIds = new TreeSet<>();
        for (PackageInfo info : packages) {
            ApplicationInfo app = info.applicationInfo;
            if (app == null) continue;
            // With the package of its library, which is a package of its own.
            boolean webView = webViews.contains(info.packageName)
                    || (app.sourceDir != null && webViewFiles.contains(app.sourceDir));
            String signer = signerOf(info);
            boolean system = isSystem(info);
            if (named && system) printCertificates(info, organization);
            boolean part = system && (isSignedLike(signer, rom, organization)
                    || (app.sourceDir != null && app.sourceDir.startsWith("/apex/")));
            if (system) print("system", info.packageName);
            String original = originals.containsKey(info.packageName)
                    ? originals.get(info.packageName) : app.sourceDir;
            boolean hidden = system && !webView && (contains(info.packageName, names)
                    || contains(original, names) || owners.containsKey(info.packageName));
            (hidden ? hiddenIds : otherIds).add(app.uid % UIDS_PER_USER);
            if (hidden) {
                print("hidden", info.packageName);
                print("uid", info.packageName + ' ' + app.uid % UIDS_PER_USER);
                print("path", directoryOf(original));
                // PackageManager's answer for all packages would be too large with these.
                ProviderInfo[] providers = providersOf(manager, info.packageName);
                for (int i = 0; providers != null && i < providers.length; i++) {
                    String authority = providers[i].authority;
                    if (authority != null) authorities.addAll(Arrays.asList(authority.split(";")));
                }
            }
            // Overlays, for example, have no code and never run.
            if ((app.flags & ApplicationInfo.FLAG_HAS_CODE) == 0) continue;
            for (String file : filesOf(app)) {
                if (!file.startsWith("/data/")) print(part && !webView ? "own" : "needed", file);
            }
            if (part) parts.add(app);
        }
        hiddenIds.removeAll(otherIds);
        for (int id : hiddenIds) print("app_id", String.valueOf(id));
    }

    /** The packages that Android accepts as its WebView, installed or not. */
    private static TreeSet<String> webViewPackages() {
        TreeSet<String> names = new TreeSet<>();
        try {
            Object binder = Class.forName("android.os.ServiceManager")
                    .getMethod("checkService", String.class).invoke(null, "webviewupdate");
            Object service = Class.forName("android.webkit.IWebViewUpdateService$Stub")
                    .getMethod("asInterface", IBinder.class).invoke(null, binder);
            Object[] all = service == null ? new Object[0]
                    : (Object[]) Class.forName("android.webkit.IWebViewUpdateService")
                            .getMethod("getAllWebViewPackages").invoke(service);
            for (Object provider : all) {
                names.add((String) provider.getClass().getField("packageName").get(provider));
            }
        } catch (ReflectiveOperationException | RuntimeException e) {
            e.printStackTrace(); // a device without WebView, for example
        }
        return names;
    }

    /** Adds a guess to the names of the ROM, or to the words if it would match too much. */
    private static void addName(String guess, Collection<String> names, Collection<String> words,
            List<PackageInfo> packages, Collection<String> owners) throws IOException {
        // "LineageOS" also calls itself "lineage".
        String full = plain(guess).replaceAll("project$", "");
        String word = null;
        for (String name : new String[] {full.replaceAll("(os|rom)$", ""), full}) {
            if (contains(name, names)) return;
            if (name.length() < 4 || !isPackageLabel(name, packages)) continue;
            if (isName(name) && !isCommonWord(name)) {
                names.add(name);
                return;
            }
            if (owners.contains(name)) word = name;
        }
        if (word != null) words.add(word);
    }

    private static boolean isSignedLike(String signer, String rom, String organization) {
        return signer != null && (signer.equals(rom)
                || (organization != null && organization.equals(organizationOf(signer))));
    }

    /** The second label of a package name, or null if the package may be one of Android's own. */
    private static String ownerOf(String packageName) {
        String[] labels = packageName.toLowerCase(Locale.ROOT).split("[.]");
        return labels.length < 3 || labels[0].equals("android") || labels[1].equals("android")
                || labels[1].equals("google") || labels[1].length() < 3 ? null : labels[1];
    }

    /** What the manufacturer's part of the system calls its apps, properties and services. */
    private static final String[] VENDOR_FILES = {"/vendor/build.prop", "/vendor/etc/vintf",
            "/vendor/etc/selinux/vendor_property_contexts", "/vendor/etc/selinux/vendor_seapp_contexts",
            "/vendor/etc/init", "/vendor/etc/permissions", "/vendor/app", "/vendor/priv-app",
            "/odm/etc/build.prop", "/odm/etc/vintf", "/odm/etc/init", "/odm/etc/permissions", "/odm/app"};
    private static final String[] BUILD_PROPERTIES = {"/system/build.prop",
            "/system_ext/etc/build.prop", "/product/etc/build.prop"};

    /** The words that occur in these files or, for directories, in the files in them. */
    private static TreeSet<String> usedBy(Collection<String> words, String[] paths) {
        TreeSet<String> used = new TreeSet<>();
        for (String text : new String[] {Build.BRAND, Build.MANUFACTURER}) {
            for (String word : words) {
                if (paths == VENDOR_FILES && plain(text).equals(word)) used.add(word);
            }
        }
        for (String path : paths) {
            File file = new File(path);
            File[] files = file.isDirectory() ? file.listFiles() : new File[] {file};
            for (int i = 0; files != null && i < files.length; i++) {
                String text = files[i].getName() + '\n' + readText(files[i]);
                for (String word : words) {
                    if (used.contains(word)) continue;
                    // It may be a part of any other by chance: "alphabetically".
                    if (Pattern.compile("(?i)(?<![a-z])" + Pattern.quote(word) + "(?![a-z])")
                            .matcher(text).find()) used.add(word);
                }
            }
        }
        return used;
    }

    /** Whether one of the build.prop files among these has a property "ro.OWNER.x". */
    private static boolean hasProperties(String owner, String[] paths) {
        Pattern property = Pattern.compile("(?m)^ro[.]" + Pattern.quote(owner) + "[._]");
        for (String path : paths) {
            if (path.endsWith("/build.prop") && property.matcher(readText(new File(path))).find()) return true;
        }
        return false;
    }

    private static String readText(File file) {
        // Text files of this kind are small.
        if (!file.isFile() || file.length() > 4 << 20) return "";
        byte[] data = new byte[(int) file.length()];
        try (InputStream in = new java.io.FileInputStream(file)) {
            for (int at = 0, n; at < data.length && (n = in.read(data, at, data.length - at)) > 0; at += n) {}
        } catch (IOException e) {
            return "";
        }
        return new String(data, StandardCharsets.ISO_8859_1);
    }

    private static ProviderInfo[] providersOf(PackageManager manager, String packageName) {
        try {
            return manager.getPackageInfo(packageName, PackageManager.GET_PROVIDERS
                    | PackageManager.MATCH_DISABLED_COMPONENTS).providers;
        } catch (PackageManager.NameNotFoundException e) {
            return null; // uninstalled for this user
        }
    }

    /** Like "service list", but with the services that this module takes off that list. */
    private static void listServices(Collection<String> names, Collection<String> words)
            throws ReflectiveOperationException {
        Class<?> manager = Class.forName("android.os.ServiceManager");
        TreeSet<String> services = new TreeSet<>(
                Arrays.asList((String[]) manager.getMethod("listServices").invoke(null)));
        try {
            Object[] all = (Object[]) manager.getMethod("getServiceDebugInfo").invoke(null);
            for (int i = 0; all != null && i < all.length; i++) {
                services.add((String) all[i].getClass().getField("name").get(all[i]));
            }
        } catch (NoSuchMethodException e) {
            // Android 10; this module does not filter the list there.
        }
        for (String service : services) {
            String type = null;
            try {
                IBinder binder = (IBinder) manager.getMethod("checkService", String.class)
                        .invoke(null, service);
                if (binder != null) type = binder.getInterfaceDescriptor();
            } catch (Exception e) {
                // It has just ended; its name is enough.
            }
            if (contains(service, names) || contains(type, names)
                    || containsWord(service, words) || containsWord(type, words)) {
                print("service", service);
                flush();
            }
        }
    }

    private interface Visitor {
        void visit(String code);
    }

    /** "arising" in the licenses, for example. */
    private static boolean isPartOfWord(String name) throws IOException {
        Pattern pattern = Pattern.compile("[a-z]" + name);
        File licenses = new File("/system/etc/NOTICE.xml.gz");
        if (!licenses.isFile()) return false;
        try (java.io.BufferedReader reader = new java.io.BufferedReader(new java.io.InputStreamReader(
                new java.util.zip.GZIPInputStream(new java.io.FileInputStream(licenses)),
                StandardCharsets.ISO_8859_1))) {
            for (String line; (line = reader.readLine()) != null; ) {
                if (pattern.matcher(line.toLowerCase(Locale.ROOT)).find()) return true;
            }
        }
        return false;
    }

    private static String[] frameworkJars() {
        return System.getProperty("java.boot.class.path", "").split(":");
    }

    private static String[] coreJars() {
        List<String> jars = new ArrayList<>();
        for (String jar : frameworkJars()) {
            if (jar.startsWith("/apex/com.android.art/") || jar.startsWith("/apex/com.android.i18n/")) jars.add(jar);
        }
        return jars.toArray(new String[0]);
    }

    /** Shows the code of the framework that runs in every app, one character per byte. */
    private static void visitFramework(Visitor visitor) throws IOException {
        visitJars(frameworkJars(), visitor);
    }

    private static void visitJars(String[] jars, Visitor visitor) throws IOException {
        for (String jar : jars) {
            if (!new File(jar).isFile()) continue;
            try (ZipFile zip = new ZipFile(jar)) {
                for (Enumeration<? extends ZipEntry> all = zip.entries(); all.hasMoreElements(); ) {
                    ZipEntry entry = all.nextElement();
                    if (!entry.getName().endsWith(".dex")) continue;
                    byte[] data = new byte[(int) entry.getSize()];
                    try (InputStream in = zip.getInputStream(entry)) {
                        for (int at = 0, n; at < data.length
                                && (n = in.read(data, at, data.length - at)) > 0; at += n) {}
                    }
                    visitor.visit(new String(data, StandardCharsets.ISO_8859_1));
                }
            }
        }
    }

    private static void searchFramework(final Collection<String> authorities) throws IOException {
        visitFramework(new Visitor() {
            @Override
            public void visit(String code) {
                for (String authority : authorities) {
                    if (code.contains(authority)) print("framework", authority);
                }
            }
        });
    }

    /**
     * The Settings app shows the version of the ROM, for example. The media provider sets up the
     * ringtone of each new user by "ro.config.ringtone", which the module changes, too.
     */
    private static void searchApps(List<ApplicationInfo> apps, final Collection<String> names,
            final Collection<String> words) throws IOException {
        Map<String, Boolean> searched = new HashMap<>(); // several apps use the same libraries
        TreeSet<String> processes = new TreeSet<>();
        for (ApplicationInfo app : apps) {
            for (String file : filesOf(app)) {
                Boolean reads = searched.get(file);
                if (reads == null) {
                    final boolean[] found = new boolean[1];
                    visitJars(new String[] {file}, new Visitor() {
                        @Override
                        public void visit(String code) {
                            found[0] |= code.contains("ensureDefaultRingtones")
                                    || hasRomProperty(code, names, words);
                        }
                    });
                    searched.put(file, reads = found[0]);
                }
                if (reads) processes.add(processOf(app));
            }
        }
        for (ApplicationInfo app : apps) {
            if (processes.contains(processOf(app))) print("reader", app.packageName);
        }
    }

    private static String processOf(ApplicationInfo app) {
        return app.uid + ":" + app.processName;
    }

    private static boolean hasRomProperty(String code, Collection<String> names,
            Collection<String> words) {
        for (int at = -1; (at = code.indexOf("ro.", at + 1)) >= 0; ) {
            int end = at;
            while (end < code.length() && (Character.isLetterOrDigit(code.charAt(end))
                    || "._-".indexOf(code.charAt(end)) >= 0)) end++;
            String name = code.substring(at, end);
            // Not the end of another string, such as "Zero."
            boolean starts = at == 0 || !Character.isLetter(code.charAt(at - 1));
            if (starts && (contains(name, names) || containsWord(name, words))) return true;
        }
        return false;
    }

    /** Whether a package has the name between two dots, like org.lineageos.etar. */
    private static boolean isPackageLabel(String name, List<PackageInfo> packages) {
        for (PackageInfo info : packages) {
            if (isSystem(info) && hasLabel(info.packageName.split("[.]"), name)) return true;
        }
        return false;
    }

    private static boolean hasLabel(String[] labels, String name) {
        for (String label : labels) {
            if (label.equalsIgnoreCase(name) || label.equalsIgnoreCase(name + "os")) return true;
        }
        return false;
    }

    /**
     * Whether the name also means something else, so that it would match far too much: "custom" and
     * "pixel" are parts of Android's own class names. The ROM's additions are in packages or
     * properties with exactly its name.
     */
    private static boolean isCommonWord(final String name) throws IOException {
        for (String text : new String[] {Build.BRAND, Build.MANUFACTURER, Build.MODEL, Build.DEVICE,
                Build.BOARD, Build.HARDWARE}) {
            if (plain(text).contains(name)) return true;
        }
        final boolean[] found = new boolean[1];
        // No ROM changes the core libraries, which come as a module of their own.
        visitJars(coreJars(), new Visitor() {
            @Override
            public void visit(String code) {
                found[0] |= contains(code, Arrays.asList(name));
            }
        });
        if (found[0] || isPartOfWord(name)) return true;
        final Pattern type = Pattern.compile("Landroid/[\\w/$]*(?i:" + name + ")[\\w/$]*;");
        visitFramework(new Visitor() {
            @Override
            public void visit(String code) {
                Matcher matcher = type.matcher(code);
                while (!found[0] && matcher.find()) {
                    String[] labels = matcher.group().split("/");
                    found[0] = !hasLabel(Arrays.copyOf(labels, labels.length - 1), name);
                }
            }
        });
        File properties = new File("/system/etc/selinux/plat_property_contexts");
        if (found[0] || !properties.isFile()) return found[0];
        try (java.util.Scanner scanner = new java.util.Scanner(properties, "UTF-8")) {
            while (scanner.hasNextLine()) {
                String property = scanner.nextLine().split("\\s", 2)[0].toLowerCase(Locale.ROOT);
                if (!property.startsWith("#") && property.contains(name)
                        && !hasLabel(property.split("[.]"), name)) return true;
            }
        }
        return false;
    }

    private static boolean isSystem(PackageInfo info) {
        return info.applicationInfo != null
                && (info.applicationInfo.flags & ApplicationInfo.FLAG_SYSTEM) != 0;
    }

    // Not the overlays that change its resources: without them, Android uses the original ones.
    private static List<String> filesOf(ApplicationInfo app) {
        List<String> files = new ArrayList<>();
        if (app.sourceDir != null) files.add(app.sourceDir);
        add(files, app.splitSourceDirs);
        add(files, app.sharedLibraryFiles);
        return files;
    }

    private static void add(List<String> files, String[] more) {
        if (more != null) files.addAll(Arrays.asList(more));
    }

    private static void print(String kind, String value) {
        if (value != null && value.indexOf('\n') < 0) lines.add(kind + "\t" + value);
    }

    private static boolean contains(String text, Collection<String> names) {
        if (text == null) return false;
        String lower = text.toLowerCase(Locale.ROOT);
        for (String name : names) {
            if (lower.contains(name)) return true;
        }
        return false;
    }

    /** Like contains_rom_name() in rom_packages.cpp: "org.evolution.IThing", but not "Evolution". */
    private static boolean containsWord(String text, Collection<String> words) {
        if (text == null) return false;
        for (String word : words) {
            if (Pattern.compile("(?<![a-zA-Z])" + Pattern.quote(word) + "(?![a-zA-Z])")
                    .matcher(text).find()) return true;
        }
        return false;
    }

    /** The directory of the package, or the file if it shares its directory with others. */
    private static String directoryOf(String apk) {
        if (apk == null || apk.startsWith("/data/")) return null;
        File file = new File(apk);
        String name = file.getName();
        boolean own = name.endsWith(".apk") && file.getParentFile() != null
                && file.getParentFile().getName().equals(name.substring(0, name.length() - 4));
        return own ? file.getParent() : apk;
    }

    /** The subject of the certificate, or null. */
    private static String signerOf(PackageInfo info) {
        Signature[] signers = info.signingInfo == null ? null
                : info.signingInfo.getApkContentsSigners();
        return signers == null || signers.length == 0 ? null : subjectOf(signers[0]);
    }

    private static String subjectOf(Signature signature) {
        try {
            return ((X509Certificate) CertificateFactory.getInstance("X.509")
                    .generateCertificate(new ByteArrayInputStream(signature.toByteArray())))
                    .getSubjectX500Principal().getName();
        } catch (Exception e) {
            return null; // not readable
        }
    }

    /** Prints those that name the ROM, in hexadecimal digits. */
    private static void printCertificates(PackageInfo info, String organization) {
        if (info.signingInfo == null) return;
        List<Signature> signatures = new ArrayList<>();
        // The second one has the previous certificates, too, but is null for several signers.
        for (Signature[] some : new Signature[][] {info.signingInfo.getApkContentsSigners(),
                info.signingInfo.getSigningCertificateHistory()}) {
            if (some != null) signatures.addAll(Arrays.asList(some));
        }
        for (Signature signature : signatures) {
            if (organization.equals(organizationOf(subjectOf(signature)))) {
                print("certificate", signature.toCharsString());
            }
        }
    }

    private static String organizationOf(String subject) {
        if (subject == null) return null;
        Matcher matcher = Pattern.compile("(?:^|,)O=((?:\\\\.|[^,\\\\])+)").matcher(subject);
        return matcher.find() ? matcher.group(1).replace("\\", "") : null;
    }

    /**
     * False for "Android" and "Unknown", the defaults of AOSP's instructions and of keytool, and for
     * what is too short to search for.
     */
    private static boolean isName(String name) {
        return name.length() >= 5 && !name.contains("android") && !name.contains("google")
                && !name.equals("unknown");
    }

    private static String plain(String text) {
        return text.toLowerCase(Locale.ROOT).replaceAll("[^a-z0-9]", "");
    }
}
