package com.lineage_hide.module;

import java.io.IOException;
import java.io.RandomAccessFile;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.nio.channels.FileChannel;
import java.nio.charset.StandardCharsets;
import java.security.MessageDigest;
import java.security.NoSuchAlgorithmException;
import java.util.zip.Adler32;
import java.util.zip.CRC32;
import java.util.zip.Checksum;

/**
 * Corrects the checksums in the neutral copy of a JAR or APK, whose names were replaced by others
 * of the same length: those of the ZIP entries and those in the headers of DEX files. Otherwise
 * reading the copy could fail. Run by common.sh as root:
 *
 * <pre>CLASSPATH=classes.dex app_process / com.lineage_hide.module.ZipChecksums ORIGINAL COPY</pre>
 *
 * <p>Changes only what is right in the original.
 */
final class ZipChecksums {
    private static final int END_OF_DIRECTORY = 0x06054b50;
    private static final int END_SIZE = 22;
    private static final int DIRECTORY_ENTRY = 0x02014b50;
    private static final int DIRECTORY_ENTRY_SIZE = 46;
    private static final int LOCAL_ENTRY_SIZE = 30;
    private static final int LOCAL_CRC = 14;

    /** Offsets in the header of a DEX file. */
    private static final int DEX_ADLER = 8;
    private static final int DEX_SHA1 = 12;
    private static final int DEX_SIZE = 32;
    private static final int DEX_HEADER_SIZE = 112;

    private final ByteBuffer original;
    private final ByteBuffer copy;

    private ZipChecksums(ByteBuffer original, ByteBuffer copy) {
        this.original = original.order(ByteOrder.LITTLE_ENDIAN);
        this.copy = copy.order(ByteOrder.LITTLE_ENDIAN);
    }

    public static void main(String[] arguments) throws IOException, NoSuchAlgorithmException {
        try (RandomAccessFile from = new RandomAccessFile(arguments[0], "r");
                RandomAccessFile to = new RandomAccessFile(arguments[1], "rw")) {
            if (from.length() != to.length()) throw new IOException("not a copy");
            new ZipChecksums(from.getChannel().map(FileChannel.MapMode.READ_ONLY, 0, from.length()),
                    to.getChannel().map(FileChannel.MapMode.READ_WRITE, 0, to.length())).correct();
        }
    }

    private void correct() throws IOException, NoSuchAlgorithmException {
        int end = original.limit() - END_SIZE;
        while (end >= 0 && original.getInt(end) != END_OF_DIRECTORY) end--;
        if (end < 0) throw new IOException("not a ZIP file");
        int count = original.getShort(end + 10) & 0xffff;
        int entry = original.getInt(end + 16);
        for (int i = 0; i < count; i++) {
            if (original.getInt(entry) != DIRECTORY_ENTRY) throw new IOException("bad directory");
            int nameLength = original.getShort(entry + 28) & 0xffff;
            // The contents of a compressed entry are the original ones.
            if (original.getShort(entry + 10) == 0) {
                byte[] name = new byte[nameLength];
                for (int k = 0; k < nameLength; k++) {
                    name[k] = original.get(entry + DIRECTORY_ENTRY_SIZE + k);
                }
                correctEntry(entry, new String(name, StandardCharsets.UTF_8).endsWith(".dex"));
            }
            entry += DIRECTORY_ENTRY_SIZE + nameLength + (original.getShort(entry + 30) & 0xffff)
                    + (original.getShort(entry + 32) & 0xffff);
        }
    }

    private void correctEntry(int entry, boolean isDex) throws NoSuchAlgorithmException {
        int size = original.getInt(entry + 20);
        int local = original.getInt(entry + 42);
        int start = local + LOCAL_ENTRY_SIZE + (original.getShort(local + 26) & 0xffff)
                + (original.getShort(local + 28) & 0xffff);
        if (range(original, start, size).equals(range(copy, start, size))) return;
        if (isDex) {
            // One entry may hold several of them.
            int dex = start;
            while (dex + DEX_HEADER_SIZE <= start + size) {
                int dexSize = original.getInt(dex + DEX_SIZE);
                if (dexSize < DEX_HEADER_SIZE || dexSize > start + size - dex) break;
                correctDex(dex, dexSize);
                dex += dexSize;
            }
        }
        int crc = checksum(new CRC32(), original, start, size);
        if (original.getInt(entry + 16) != crc) return;
        int corrected = checksum(new CRC32(), copy, start, size);
        copy.putInt(entry + 16, corrected);
        // This may be zero, with the checksum behind the contents.
        if (original.getInt(local + LOCAL_CRC) == crc) copy.putInt(local + LOCAL_CRC, corrected);
    }

    private void correctDex(int dex, int size) throws NoSuchAlgorithmException {
        byte[] sha1 = sha1(copy, dex, size);
        if (range(original, dex + DEX_SHA1, sha1.length).equals(
                ByteBuffer.wrap(sha1(original, dex, size)))) {
            for (int i = 0; i < sha1.length; i++) copy.put(dex + DEX_SHA1 + i, sha1[i]);
        }
        if (original.getInt(dex + DEX_ADLER)
                == checksum(new Adler32(), original, dex + DEX_SHA1, size - DEX_SHA1)) {
            copy.putInt(dex + DEX_ADLER,
                    checksum(new Adler32(), copy, dex + DEX_SHA1, size - DEX_SHA1));
        }
    }

    private static byte[] sha1(ByteBuffer data, int dex, int size) throws NoSuchAlgorithmException {
        MessageDigest digest = MessageDigest.getInstance("SHA-1");
        digest.update(range(data, dex + DEX_SIZE, size - DEX_SIZE));
        return digest.digest();
    }

    private static int checksum(Checksum checksum, ByteBuffer data, int start, int size) {
        ByteBuffer range = range(data, start, size);
        byte[] buffer = new byte[1 << 16];
        while (range.hasRemaining()) {
            int count = Math.min(buffer.length, range.remaining());
            range.get(buffer, 0, count);
            checksum.update(buffer, 0, count);
        }
        return (int) checksum.getValue();
    }

    private static ByteBuffer range(ByteBuffer data, int start, int size) {
        ByteBuffer range = data.duplicate();
        range.position(start).limit(start + size);
        return range;
    }
}
