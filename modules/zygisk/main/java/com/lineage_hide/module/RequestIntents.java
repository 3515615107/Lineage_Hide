package com.lineage_hide.module;

import android.content.ClipData;
import android.content.ComponentName;
import android.content.Intent;
import android.net.Uri;
import android.os.IBinder;
import android.os.IInterface;
import android.os.Parcel;
import android.util.SparseArray;

import java.lang.reflect.Field;
import java.lang.reflect.Method;
import java.util.Arrays;
import java.util.Collection;

/**
 * Finds the intent in the calls of an AIDL interface, whatever the method and the version of
 * Android, and replaces targets that apps must not see by ones that do not exist.
 *
 * <p>Every method of IActivityManager and IActivityTaskManager takes one intent, or one array of
 * them, after a few binders, strings and numbers.
 */
final class RequestIntents {
    /**
     * With these an app returns an intent that it got from the system, which compares it. The
     * result of an activity belongs to its caller, and may be anything.
     */
    private static final Collection<String> RETURNING = Arrays.asList(
            "publishService", "unbindFinished", "serviceDoneExecuting", "finishActivity");

    private static final class Call {
        /** The types of the arguments before the intent. */
        final Class<?>[] before;
        final boolean isArray;

        Call(Method method, int position) {
            Class<?>[] types = method.getParameterTypes();
            before = Arrays.copyOf(types, position);
            isArray = types[position].isArray();
        }
    }

    private final String descriptor;
    private final SparseArray<Call> calls = new SparseArray<>();

    RequestIntents(String descriptor) throws ReflectiveOperationException {
        this.descriptor = descriptor;
        Class<?> stub = Class.forName(descriptor + "$Stub");
        for (Method method : Class.forName(descriptor).getDeclaredMethods()) {
            int position = intentPosition(method.getParameterTypes());
            if (position < 0 || RETURNING.contains(method.getName())) continue;
            Field code = stub.getDeclaredField("TRANSACTION_" + method.getName());
            code.setAccessible(true);
            calls.put(code.getInt(null), new Call(method, position));
        }
    }

    private static int intentPosition(Class<?>[] types) {
        for (int i = 0; i < types.length; i++) {
            if (types[i] == Intent.class || types[i] == Intent[].class) return i;
            if (!isBinder(types[i]) && types[i] != String.class && types[i] != int.class) return -1;
        }
        return -1;
    }

    private static boolean isBinder(Class<?> type) {
        return type == IBinder.class || IInterface.class.isAssignableFrom(type);
    }

    /** Returns the request to send instead, or null if it may stay as it is. */
    Parcel withoutHiddenTargets(int code, Parcel data) {
        return rewrite(code, data, false);
    }

    /**
     * The original request without the escapes in the addresses that are hidden, or null if there
     * are none. That is how the messages of Android show them.
     */
    Parcel withPlainAddresses(int code, Parcel data) {
        return rewrite(code, data, true);
    }

    private Parcel rewrite(int code, Parcel data, boolean plain) {
        Call call = calls.get(code);
        if (call == null) return null;
        data.setDataPosition(0);
        try {
            data.enforceInterface(descriptor);
            for (Class<?> type : call.before) {
                if (type == int.class) {
                    data.readInt();
                } else if (type == String.class) {
                    data.readString();
                } else {
                    data.readStrongBinder();
                }
            }
            int start = data.dataPosition();
            Intent[] intents = call.isArray
                    ? data.createTypedArray(Intent.CREATOR)
                    : new Intent[] {data.readTypedObject(Intent.CREATOR)};
            int end = data.dataPosition();
            boolean changed = false;
            for (int i = 0; intents != null && i < intents.length; i++) {
                for (Intent intent = intents[i]; intent != null; intent = intent.getSelector()) {
                    changed |= replaceUris(intent, plain);
                    if (!plain) changed |= hideTarget(intent);
                }
            }
            if (!changed) return null;

            Parcel request = Parcel.obtain();
            request.appendFrom(data, 0, start);
            if (call.isArray) {
                request.writeTypedArray(intents, 0);
            } else {
                request.writeTypedObject(intents[0], 0);
            }
            request.appendFrom(data, end, data.dataSize() - end);
            return request;
        } finally {
            data.setDataPosition(0);
        }
    }

    private static boolean hideTarget(Intent intent) {
        boolean changed = false;
        ComponentName component = intent.getComponent();
        if (component != null) {
            String packageName = component.getPackageName();
            String className = component.getClassName();
            boolean hidePackage = isHiddenTarget(packageName);
            if (hidePackage || isHiddenTarget(className)) {
                // Messages abbreviate a class that starts with its package.
                boolean isShort = hidePackage && className.startsWith(packageName + ".");
                intent.setComponent(new ComponentName(
                        hidePackage ? blank(packageName) : packageName,
                        isShort ? blank(packageName) + className.substring(packageName.length())
                                : blank(className)));
                changed = true;
            }
        }
        if (intent.getPackage() != null && isHiddenTarget(intent.getPackage())) {
            intent.setSelector(null); // setPackage() refuses to have both
            intent.setPackage(blank(intent.getPackage()));
            changed = true;
        }
        if (intent.getAction() != null && isHiddenAction(intent.getAction())) {
            intent.setAction(blank(intent.getAction()));
            changed = true;
        }
        return changed;
    }

    /**
     * An intent that grants access to a provider of the ROM fails with an exception; one for a
     * provider that does not exist is sent.
     */
    private static boolean replaceUris(Intent intent, boolean plain) {
        Uri data = replacementOf(intent.getData(), plain);
        boolean changed = data != intent.getData();
        if (changed) intent.setDataAndType(data, intent.getType());
        ClipData clip = intent.getClipData();
        boolean replaceClip = false;
        for (int i = 0; clip != null && i < clip.getItemCount(); i++) {
            ClipData.Item item = clip.getItemAt(i);
            replaceClip |= replacementOf(item.getUri(), plain) != item.getUri();
            if (item.getIntent() != null) changed |= replaceUris(item.getIntent(), plain);
        }
        if (!replaceClip) return changed;
        ClipData copy = null;
        for (int i = 0; i < clip.getItemCount(); i++) {
            ClipData.Item item = clip.getItemAt(i);
            item = new ClipData.Item(item.getText(), item.getHtmlText(), item.getIntent(),
                    replacementOf(item.getUri(), plain));
            if (copy == null) {
                copy = new ClipData(clip.getDescription(), item);
            } else {
                copy.addItem(item);
            }
        }
        intent.setClipData(copy);
        return true;
    }

    /**
     * Another address if this one belongs to a provider of the ROM. It may spell the name with
     * escapes, "lineage%73ettings", and "10@NAME" is that of another user.
     */
    private static Uri replacementOf(Uri uri, boolean plain) {
        if (uri == null || !"content".equals(uri.getScheme()) || uri.getAuthority() == null) return uri;
        String authority = uri.getAuthority();
        int start = authority.lastIndexOf('@') + 1;
        String name = authority.substring(start);
        if (!isHiddenAuthority(name)) return uri;
        String user = Uri.encode(authority.substring(0, start),
                uri.getEncodedAuthority().indexOf('@') < 0 ? null : "@");
        if (!plain) return uri.buildUpon().encodedAuthority(user + blank(name)).build();
        return uri.getEncodedAuthority().equals(user + name) ? uri
                : uri.buildUpon().encodedAuthority(user + name).build();
    }

    private static String blank(String name) {
        char[] characters = new char[name.length()];
        Arrays.fill(characters, '_');
        return new String(characters);
    }

    /** Whether name is a package or class of the ROM. */
    private static native boolean isHiddenTarget(String name);

    private static native boolean isHiddenAction(String action);

    private static native boolean isHiddenAuthority(String authority);
}
