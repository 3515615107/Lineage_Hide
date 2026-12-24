package com.lineage_hide.module;

import android.app.ActivityManager;
import android.content.Context;
import android.content.pm.PackageManager;
import android.os.Binder;
import android.os.IBinder;
import android.os.IInterface;
import android.os.Parcel;
import android.os.ParcelFileDescriptor;
import android.os.RemoteException;
import android.system.ErrnoException;
import android.system.Os;
import android.system.StructStat;
import android.util.LruCache;

import java.io.BufferedReader;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStreamReader;
import java.io.OutputStream;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.IdentityHashMap;
import java.util.LinkedHashMap;
import java.util.List;
import java.util.Map;

/**
 * Stands in for a system service in the list of Android's service manager.
 *
 * <p>Calls of ordinary apps pass through the native filter, whether they come from Java or native
 * code. All other callers reach the service directly. Code in system_server never sees the wrapper:
 * it takes the place of the service when a parcel leaves the process. See binder_hook.h.
 */
final class FilteredService extends Binder {
    // IBinder.SHELL_COMMAND_TRANSACTION, "cmd SERVICE ...".
    private static final int SHELL_COMMAND = ('_' << 24) | ('C' << 16) | ('M' << 8) | 'D';

    // What serviceKind() returns.
    private static final int FILTERED = 1;
    private static final int ANSWERS_PACKAGE_QUERIES = 2;
    private static final int TAKES_INTENTS = 4;

    private static final int UIDS_PER_USER = 100000;
    /** Process.FIRST_APP_ZYGOTE_ISOLATED_UID; the other isolated processes come after these. */
    private static final int FIRST_ISOLATED_UID = 90000;

    /** A hidden constant of PackageManager. */
    private static final int MATCH_ANY_USER = 0x00400000;

    /** Whether the owner of an isolated process is an ordinary app, by uid and pid. */
    private static final LruCache<Long, Boolean> isolated = new LruCache<>(64);
    private static volatile Context systemContext;

    /** Never changed, only replaced, because every binder that is written is looked up here. */
    private static volatile Map<IBinder, FilteredService> wrappers = new IdentityHashMap<>();

    private final Binder service;
    private final boolean answersPackageQueries;
    private final RequestIntents intents;

    private FilteredService(Binder service, int kind) throws ReflectiveOperationException {
        this.service = service;
        this.answersPackageQueries = (kind & ANSWERS_PACKAGE_QUERIES) != 0;
        this.intents = (kind & TAKES_INTENTS) != 0
                ? new RequestIntents(service.getInterfaceDescriptor()) : null;
    }

    /** What to write into a parcel in place of binder, or null for the object itself. */
    static FilteredService wrapperOf(IBinder binder) {
        return wrappers.get(binder);
    }

    private static synchronized void wrap(Binder service, int kind)
            throws ReflectiveOperationException {
        if (wrappers.containsKey(service)) return;
        Map<IBinder, FilteredService> extended = new IdentityHashMap<>(wrappers);
        extended.put(service, new FilteredService(service, kind));
        wrappers = extended;
    }

    /**
     * Takes the arguments of IServiceManager.addService(), which start at position. Returns a copy
     * that registers a wrapper instead, or takes the ROM's own service off the lists as
     * HideServices does; null if the service needs neither.
     */
    static Parcel changeRegistration(Parcel request, int position)
            throws ReflectiveOperationException {
        request.setDataPosition(position);
        String name = request.readString();
        int before = request.dataPosition();
        IBinder service = request.readStrongBinder();
        int after = request.dataPosition();
        // boolean allowIsolated, int dumpPriority
        boolean unlist = isHiddenService(name, service instanceof Binder
                ? ((Binder) service).getInterfaceDescriptor() : null) && request.dataAvail() == 8;
        int kind = service instanceof Binder
                ? serviceKind(name, ((Binder) service).getInterfaceDescriptor()) : 0;
        if ((kind & FILTERED) != 0) {
            wrap((Binder) service, kind);
        } else if (!unlist) {
            return null;
        }

        Parcel copy = Parcel.obtain();
        copy.appendFrom(request, 0, before);
        copy.writeStrongBinder(service); // the wrapper, if there is one now
        if (unlist) {
            copy.appendFrom(request, after, 4);
            copy.writeInt(0);
        } else {
            copy.appendFrom(request, after, request.dataSize() - after);
        }
        return copy;
    }

    @Override
    public String getInterfaceDescriptor() {
        return service.getInterfaceDescriptor();
    }

    @Override
    public IInterface queryLocalInterface(String descriptor) {
        return service.queryLocalInterface(descriptor);
    }

    @Override
    protected boolean onTransact(int code, Parcel data, Parcel reply, int flags)
            throws RemoteException {
        int uid = getCallingUid();
        if (!isFiltered(uid)) return service.transact(code, data, reply, flags);
        Parcel request = null;
        Parcel plain = null;
        try {
            // The output does not need a reply, so this includes one-way calls.
            if (code == SHELL_COMMAND) return shellCommand(data, reply, flags);
            if (code < FIRST_CALL_TRANSACTION || code > LAST_CALL_TRANSACTION) {
                return service.transact(code, data, reply, flags);
            }
            if (intents != null) request = intents.withoutHiddenTargets(code, data);
            if (request == null) return filter(uid, code, data, reply, flags, answersPackageQueries);
            boolean result = filter(uid, code, request, reply, flags, answersPackageQueries);
            if (reply != null && (flags & FLAG_ONEWAY) == 0) {
                plain = intents.withPlainAddresses(code, data);
                restoreNames(plain != null ? plain : data, request, reply);
            }
            return result;
        } catch (RemoteException | RuntimeException e) {
            removeWrapper(e);
            throw e;
        } finally {
            if (request != null) request.recycle();
            if (plain != null) plain.recycle();
        }
    }

    /**
     * Whether the caller gets filtered answers. An isolated process counts as the app that it works
     * for: a browser of the ROM shows its pages in processes that ask for the browser's package, and
     * that end if there is none.
     */
    private static boolean isFiltered(int uid) {
        if (!isOrdinaryApp(uid)) return false;
        if (uid % UIDS_PER_USER < FIRST_ISOLATED_UID) return true;
        // Zero for one-way calls, which get no answer anyway.
        int pid = getCallingPid();
        if (pid == 0) return true;
        long process = (long) uid << 32 | pid;
        Boolean known = isolated.get(process);
        if (known != null) return known;
        long identity = clearCallingIdentity();
        try {
            List<ActivityManager.RunningAppProcessInfo> processes = systemContext()
                    .getSystemService(ActivityManager.class).getRunningAppProcesses();
            for (int i = 0; processes != null && i < processes.size(); i++) {
                if (processes.get(i).pid != pid) continue;
                boolean ordinary = isOrdinaryApp(processes.get(i).uid);
                isolated.put(process, ordinary);
                return ordinary;
            }
            // Its first call registers it. Only later ones ask for packages.
        } catch (ReflectiveOperationException | RuntimeException e) {
            // Without an answer it is one of an ordinary app.
        } finally {
            restoreCallingIdentity(identity);
        }
        return true;
    }

    /** Called by the native filter: whether any user has an app of this name. */
    private static boolean isInstalled(String packageName) {
        long identity = clearCallingIdentity();
        try {
            systemContext().getPackageManager().getPackageUid(packageName, MATCH_ANY_USER);
            return true;
        } catch (PackageManager.NameNotFoundException | ReflectiveOperationException
                | RuntimeException e) {
            return false;
        } finally {
            restoreCallingIdentity(identity);
        }
    }

    private static Context systemContext() throws ReflectiveOperationException {
        Context context = systemContext;
        if (context == null) {
            Class<?> thread = Class.forName("android.app.ActivityThread");
            systemContext = context = (Context) thread.getMethod("getSystemContext")
                    .invoke(thread.getMethod("currentActivityThread").invoke(null));
        }
        return context;
    }

    /** Called by the native filter. Exceptions become part of the reply, like in Binder itself. */
    private boolean forward(int code, Parcel data, Parcel reply, int flags) throws RemoteException {
        // A second attempt must not leave the end of the first one behind.
        if (reply != null) reply.setDataSize(0);
        try {
            return service.transact(code, data, reply, flags);
        } catch (RemoteException | RuntimeException e) {
            if (reply == null) throw e;
            removeWrapper(e);
            reply.setDataSize(0);
            reply.setDataPosition(0);
            reply.writeException(e);
            reply.setDataPosition(0);
            return true;
        }
    }

    /** The caller gets part of the stack trace; leaves it as if Binder had called the service. */
    private static void removeWrapper(Throwable e) {
        List<StackTraceElement> trace = new ArrayList<>(Arrays.asList(e.getStackTrace()));
        String prefix = FilteredService.class.getName();
        prefix = prefix.substring(0, prefix.lastIndexOf('.') + 1);
        for (int i = trace.size() - 1; i >= 0; i--) {
            if (!trace.get(i).getClassName().startsWith(prefix)) continue;
            trace.remove(i);
            // The call that led from here to the service.
            if (i > 0 && trace.get(i - 1).getClassName().equals(Binder.class.getName())
                    && trace.get(i - 1).getMethodName().equals("transact")) {
                trace.remove(--i);
            }
        }
        e.setStackTrace(trace.toArray(new StackTraceElement[0]));
    }

    /** Runs a command with names that do not exist in place of hidden ones, and filters its output. */
    private boolean shellCommand(Parcel data, Parcel reply, int flags) throws RemoteException {
        Parcel request = Parcel.obtain();
        try (ParcelFileDescriptor in = data.readFileDescriptor()) {
            int afterIn = data.dataPosition();
            try (ParcelFileDescriptor out = data.readFileDescriptor()) {
                int afterOut = data.dataPosition();
                try (ParcelFileDescriptor err = data.readFileDescriptor()) {
                    int afterErr = data.dataPosition();
                    String[] arguments;
                    try {
                        arguments = data.createStringArray();
                    } catch (RuntimeException e) {
                        // The service fails in the same way and prints nothing.  It leaves its copies
                        // of the descriptors to the garbage collector, too late to wait for the end.
                        return service.transact(SHELL_COMMAND, data, reply, flags);
                    }
                    int rest = data.dataPosition();
                    // Binder ignores such a command.
                    if (out == null) return service.transact(SHELL_COMMAND, data, reply, flags);

                    Map<String, String> replaced = replaceHidden(arguments);
                    // One pipe keeps the order of what goes to the same place.
                    Output output = new Output(out, replaced);
                    Output errors = output;
                    try {
                        if (err != null && !isSameFile(out, err)) {
                            errors = new Output(err, replaced);
                        }
                        request.appendFrom(data, 0, afterIn);
                        request.writeFileDescriptor(output.pipe.getFileDescriptor());
                        if (err == null) {
                            request.appendFrom(data, afterOut, afterErr - afterOut);
                        } else {
                            request.writeFileDescriptor(errors.pipe.getFileDescriptor());
                        }
                        if (rest > afterErr) request.writeStringArray(arguments);
                        arguments = null; // the command may take long
                        request.appendFrom(data, rest, data.dataSize() - rest);
                        return service.transact(SHELL_COMMAND, request, reply, flags);
                    } finally {
                        // The service has closed its copies of the descriptors; this ends the output.
                        request.recycle();
                        request = null;
                        output.finish();
                        if (errors != output) errors.finish();
                    }
                }
            }
        } catch (IOException e) {
            throw new IllegalStateException(e);
        } finally {
            if (request != null) request.recycle();
        }
    }

    /** Replaces hidden names in arguments, and returns the originals by what replaced them. */
    private static Map<String, String> replaceHidden(String[] arguments) {
        Map<String, String> replaced = new LinkedHashMap<>();
        for (int i = 0; arguments != null && i < arguments.length; i++) {
            String placeholder = placeholderFor(arguments[i]);
            if (placeholder == null) continue;
            // Every line of output is searched for these, so keep no more than a real command has.
            if (replaced.size() < 32) replaced.putIfAbsent(placeholder, arguments[i]);
            arguments[i] = placeholder;
        }
        return replaced;
    }

    private static boolean isSameFile(ParcelFileDescriptor a, ParcelFileDescriptor b) {
        try {
            StructStat first = Os.fstat(a.getFileDescriptor());
            StructStat second = Os.fstat(b.getFileDescriptor());
            return first.st_dev == second.st_dev && first.st_ino == second.st_ino;
        } catch (ErrnoException e) {
            return false;
        }
    }

    /** Copies the visible lines from a pipe to the caller. */
    private static final class Output extends Thread {
        final ParcelFileDescriptor pipe;
        private final ParcelFileDescriptor source;
        private final ParcelFileDescriptor target;
        /** What to print instead of the names that replaced hidden ones. */
        private final Map<String, String> originals;
        private long filter;

        Output(ParcelFileDescriptor target, Map<String, String> originals) throws IOException {
            super("shell-output");
            ParcelFileDescriptor[] ends = ParcelFileDescriptor.createPipe();
            this.source = ends[0];
            this.pipe = ends[1];
            this.target = target.dup();
            this.originals = originals;
            start();
        }

        @Override
        public void run() {
            filter = createOutputFilter();
            // Latin-1 maps every byte to one character and back.
            try (BufferedReader reader = new BufferedReader(new InputStreamReader(
                            new FileInputStream(source.getFileDescriptor()),
                            StandardCharsets.ISO_8859_1));
                    OutputStream writer = new FileOutputStream(target.getFileDescriptor())) {
                StringBuilder line = new StringBuilder();
                for (int c; (c = reader.read()) >= 0; ) {
                    line.append((char) c);
                    if (c == '\n') write(writer, line);
                }
                if (line.length() > 0) write(writer, line);
                write(writer, null);
            } catch (Throwable e) {
                // The caller has gone away, and the service notices when it writes; or memory is
                // short, and an error that leaves this thread would end system_server.
            } finally {
                destroyOutputFilter(filter);
                close(source);
                close(target);
            }
        }

        private void write(OutputStream writer, StringBuilder line) throws IOException {
            String visible = filterOutput(filter, line == null ? null : line.toString());
            if (line != null) line.setLength(0);
            if (visible.isEmpty()) return;
            for (Map.Entry<String, String> name : originals.entrySet()) {
                visible = visible.replace(name.getKey(), name.getValue());
            }
            writer.write(visible.getBytes(StandardCharsets.ISO_8859_1));
        }

        /** Returns when the caller has received everything, as if the service had written to it. */
        void finish() {
            close(pipe);
            try {
                join();
            } catch (InterruptedException e) {
                Thread.currentThread().interrupt();
            }
        }

        private static void close(ParcelFileDescriptor file) {
            try {
                file.close();
            } catch (IOException e) {
                // Nothing depends on it any more.
            }
        }
    }

    private static native int serviceKind(String name, String descriptor);

    /** Whether the service itself belongs to the ROM, by its name or its interface. */
    private static native boolean isHiddenService(String name, String descriptor);

    private static native boolean isOrdinaryApp(int uid);

    private native boolean filter(int uid, int code, Parcel data, Parcel reply, int flags,
            boolean answersPackageQueries);

    /** Puts names that request hides from the service back into its reply, to an error message. */
    private static native void restoreNames(Parcel data, Parcel request, Parcel reply);

    /** What to ask about instead of argument, or null if it is not hidden. */
    private static native String placeholderFor(String argument);

    private static native long createOutputFilter();

    /** Takes a line, or null at the end, and returns what to print now. */
    private static native String filterOutput(long filter, String line);

    private static native void destroyOutputFilter(long filter);
}
