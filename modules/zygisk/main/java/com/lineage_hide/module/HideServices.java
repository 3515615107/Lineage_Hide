package com.lineage_hide.module;

import android.os.IBinder;

import java.lang.reflect.InvocationTargetException;
import java.lang.reflect.Method;

/**
 * Takes services off the lists of "service list", "cmd -l", "dumpsys -l" and
 * ServiceManager.listServices(). Run by boot-completed.sh as root:
 *
 * <pre>CLASSPATH=classes.dex app_process / com.lineage_hide.module.HideServices NAME...</pre>
 *
 * <p>The lists consist of the services whose dump priority matches the one that was asked for, so a
 * service registered without any is on none of them. Whoever knows its name still finds it, for
 * example the ROM's own apps; SELinux denies that to others. Only getServiceDebugInfo() ignores the
 * priority.
 *
 * <p>FilteredService does the same when system_server registers a service. This is for those of
 * other processes, and for when the filter in system_server is off.
 */
final class HideServices {
    public static void main(String[] names) throws ReflectiveOperationException {
        Class<?> manager = Class.forName("android.os.ServiceManager");
        Method check = manager.getMethod("checkService", String.class);
        Method add = manager.getMethod(
                "addService", String.class, IBinder.class, boolean.class, int.class);
        int status = 0;
        for (String name : names) {
            try {
                IBinder service = (IBinder) check.invoke(null, name);
                if (service != null) add.invoke(null, name, service, false, 0);
            } catch (InvocationTargetException e) {
                status = 1; // refused; the others may still work
            }
        }
        System.exit(status);
    }
}
