package com.lineage_hide.module;

import android.os.IBinder;

import java.lang.reflect.InvocationTargetException;
import java.lang.reflect.Method;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.HashMap;
import java.util.List;
import java.util.Map;

/**
 * Takes services off the lists of "service list", "cmd -l", "dumpsys -l" and
 * ServiceManager.listServices(). Waits up to SECONDS for those that are not registered yet. Run as
 * root by hide_services in common.sh:
 *
 * <pre>CLASSPATH=classes.dex app_process / com.lineage_hide.module.HideServices SECONDS NAME...</pre>
 *
 * <p>The lists consist of the services whose dump priority matches the one that was asked for, so a
 * service registered without any is on none of them. Whoever knows its name still finds it, for
 * example the ROM's own apps; SELinux denies that to others, see rom_service_rules in common.sh.
 * Only getServiceDebugInfo() ignores the priority.
 *
 * <p>FilteredService does the same when system_server registers a service. This is for those of
 * other processes, and for when the filter in system_server is off.
 */
final class HideServices {
    private static final long INTERVAL_MILLIS = 500;

    public static void main(String[] arguments)
            throws ReflectiveOperationException, InterruptedException {
        Class<?> manager = Class.forName("android.os.ServiceManager");
        Method check = manager.getMethod("checkService", String.class);
        Method list = manager.getMethod("listServices");
        Method add = manager.getMethod(
                "addService", String.class, IBinder.class, boolean.class, int.class);
        List<String> names = new ArrayList<>(Arrays.asList(arguments).subList(1, arguments.length));
        long rounds = Long.parseLong(arguments[0]) * 1000 / INTERVAL_MILLIS;
        int status = 0;
        while (true) {
            Map<String, IBinder> registered = new HashMap<>();
            for (String name : names) {
                IBinder service = (IBinder) check.invoke(null, name);
                if (service != null) registered.put(name, service);
            }
            // After the services, so that none can be registered in between and count as done.
            List<String> listed = Arrays.asList((String[]) list.invoke(null));
            for (Map.Entry<String, IBinder> entry : registered.entrySet()) {
                String name = entry.getKey();
                names.remove(name);
                if (!listed.contains(name)) continue;
                try {
                    add.invoke(null, name, entry.getValue(), false, 0);
                } catch (InvocationTargetException e) {
                    status = 1; // refused; the others may still work
                }
            }
            if (names.isEmpty() || rounds-- <= 0) break;
            Thread.sleep(INTERVAL_MILLIS);
        }
        System.exit(status);
    }
}
