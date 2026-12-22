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
 * <p>Each NAME is one of the ROM, in lower case. "guess:NAME" is a guess, and so is the
 * organization in the ROM's certificate: a guess counts if the ROM's packages use it as well and
 * Android itself does not. Prints one "KIND&lt;TAB&gt;VALUE" per line:
 *
 * <ul>
 *   <li>name, signer: the names of the ROM, and the organization in its certificate
 *   <li>system: every system package
 *   <li>hidden, path: a package that is named after the ROM, and where it lives
 *   <li>viewer: a package that was built with the ROM or is a part of Android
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
        TreeSet<String> authorities = new TreeSet<>();
        list(manager, names, authorities);
        flush();
        try {
            searchFramework(authorities);
        } catch (IOException | RuntimeException | OutOfMemoryError e) {
            e.printStackTrace();
            for (String authority : authorities) print("framework", authority);
        }
        flush();
        // Last, because it asks other processes, and one of them may hang.
        listServices(names);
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
        for (boolean may : manager.canPackageQuery(app.packageName, packages.toArray(new String[0]))) {
            if (may) return true;
        }
        return false;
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
            Collection<String> authorities) throws Exception {
        List<PackageInfo> packages = manager.getInstalledPackages(PackageManager.GET_SIGNING_CERTIFICATES
                | PackageManager.GET_SHARED_LIBRARY_FILES | PackageManager.MATCH_UNINSTALLED_PACKAGES
                | PackageManager.MATCH_DISABLED_COMPONENTS);
        String rom = null;
        for (PackageInfo info : packages) {
            if (info.packageName.equals("android")) rom = signerOf(info);
        }
        String organization = organizationOf(rom);
        TreeSet<String> guesses = new TreeSet<>();
        for (String name : new ArrayList<>(names)) {
            if (!name.startsWith("guess:")) continue;
            names.remove(name);
            guesses.add(name.substring("guess:".length()));
        }
        if (organization != null && isName(plain(organization))) {
            print("signer", organization);
            guesses.add(organization);
        }
        for (String guess : guesses) {
            // "LineageOS" also calls itself "lineage".
            String full = plain(guess).replaceAll("project$", "");
            for (String name : new String[] {full.replaceAll("(os|rom)$", ""), full}) {
                if (contains(name, names)) break;
                if (!isName(name) || !isPackageLabel(name, packages) || isCommonWord(name)) continue;
                names.add(name);
                break;
            }
        }
        for (String name : names) print("name", name);

        // An update of a system app lives elsewhere; its original stays where it was.
        Map<String, String> originals = new HashMap<>();
        for (PackageInfo info : manager.getInstalledPackages(MATCH_FACTORY_ONLY)) {
            if (info.applicationInfo != null) {
                originals.put(info.packageName, info.applicationInfo.sourceDir);
            }
        }

        for (PackageInfo info : packages) {
            ApplicationInfo app = info.applicationInfo;
            if (app == null) continue;
            String signer = signerOf(info);
            boolean system = isSystem(info);
            boolean part = system && signer != null && (signer.equals(rom)
                    || (organization != null && organization.equals(organizationOf(signer)))
                    || (app.sourceDir != null && app.sourceDir.startsWith("/apex/")));
            if (system) print("system", info.packageName);
            String original = originals.containsKey(info.packageName)
                    ? originals.get(info.packageName) : app.sourceDir;
            if (system && (contains(info.packageName, names) || contains(original, names))) {
                print("hidden", info.packageName);
                print("path", directoryOf(original));
                // PackageManager's answer for all packages would be too large with these.
                ProviderInfo[] providers = providersOf(manager, info.packageName);
                for (int i = 0; providers != null && i < providers.length; i++) {
                    String authority = providers[i].authority;
                    if (authority != null) authorities.addAll(Arrays.asList(authority.split(";")));
                }
            }
            if (part) print("viewer", info.packageName);
            // Overlays, for example, have no code and never run.
            if ((app.flags & ApplicationInfo.FLAG_HAS_CODE) != 0) {
                printFiles(part ? "own" : "needed", app);
            }
        }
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
    private static void listServices(Collection<String> names) throws ReflectiveOperationException {
        Class<?> manager = Class.forName("android.os.ServiceManager");
        TreeSet<String> services = new TreeSet<>(
                Arrays.asList((String[]) manager.getMethod("listServices").invoke(null)));
        Object[] all = (Object[]) manager.getMethod("getServiceDebugInfo").invoke(null);
        for (int i = 0; all != null && i < all.length; i++) {
            services.add((String) all[i].getClass().getField("name").get(all[i]));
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
            if (contains(service, names) || contains(type, names)) {
                print("service", service);
                flush();
            }
        }
    }

    private interface Visitor {
        void visit(String code);
    }

    /** Shows the code of the framework that runs in every app, one character per byte. */
    private static void visitFramework(Visitor visitor) throws IOException {
        for (String jar : System.getProperty("java.boot.class.path", "").split(":")) {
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
    private static void printFiles(String kind, ApplicationInfo app) {
        List<String> files = new ArrayList<>();
        files.add(app.sourceDir);
        add(files, app.splitSourceDirs);
        add(files, app.sharedLibraryFiles);
        for (String file : files) {
            if (file != null && !file.startsWith("/data/")) print(kind, file);
        }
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
        try {
            Signature[] signers = info.signingInfo.getApkContentsSigners();
            return ((X509Certificate) CertificateFactory.getInstance("X.509")
                    .generateCertificate(new ByteArrayInputStream(signers[0].toByteArray())))
                    .getSubjectX500Principal().getName();
        } catch (Exception e) {
            return null; // not signed, or not readable
        }
    }

    private static String organizationOf(String subject) {
        if (subject == null) return null;
        Matcher matcher = Pattern.compile("(?:^|,)O=((?:\\\\.|[^,\\\\])+)").matcher(subject);
        return matcher.find() ? matcher.group(1).replace("\\", "") : null;
    }

    /** False for "Android", the default of AOSP's instructions, and what is too short to search for. */
    private static boolean isName(String name) {
        return name.length() >= 5 && !name.contains("android") && !name.contains("google");
    }

    private static String plain(String text) {
        return text.toLowerCase(Locale.ROOT).replaceAll("[^a-z0-9]", "");
    }
}
