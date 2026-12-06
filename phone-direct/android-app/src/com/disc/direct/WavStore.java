package com.disc.direct;

import android.content.Context;
import android.net.Uri;

import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.io.RandomAccessFile;
import java.util.Locale;

/** Copies audio only to app-owned fixed paths and parses RIFF/WAVE metadata. */
public final class WavStore {
    public static final String INPUT_NAME = "direct-input.wav";
    private static final String TEMP_NAME = "direct-input.wav.tmp";

    private WavStore() {
    }

    public static final class Info {
        public final int formatTag;
        public final int channels;
        public final long sampleRate;
        public final int bitsPerSample;
        public final long dataBytes;
        public final double durationSeconds;

        Info(int formatTag, int channels, long sampleRate, int bitsPerSample,
             long dataBytes, double durationSeconds) {
            this.formatTag = formatTag;
            this.channels = channels;
            this.sampleRate = sampleRate;
            this.bitsPerSample = bitsPerSample;
            this.dataBytes = dataBytes;
            this.durationSeconds = durationSeconds;
        }

        public String describe() {
            return sampleRate + " Hz · " + bitsPerSample + " bit · " + channels + " 声道 · "
                    + String.format(Locale.getDefault(), "%.2f 秒", durationSeconds)
                    + " · " + formatName(formatTag);
        }

        private static String formatName(int tag) {
            if (tag == 1) return "PCM";
            if (tag == 3) return "IEEE Float";
            if (tag == 0xfffe) return "WAVE_FORMAT_EXTENSIBLE";
            return String.format(Locale.US, "格式 0x%04X", tag);
        }
    }

    public static File getInputFile(Context context) throws IOException {
        File directory = context.getExternalFilesDir(null);
        if (directory == null) {
            throw new IOException("外部应用文件目录不可用，请检查存储状态");
        }
        // This is the only path ever supplied to the Root module.
        return new File(directory, INPUT_NAME);
    }

    /** Installs the bundled sample only when no user-selected input exists. */
    public static Info ensureDefaultWav(Context context) throws IOException {
        File input = getInputFile(context);
        if (input.isFile()) {
            return parse(input);
        }
        File temp = sibling(context, TEMP_NAME);
        deleteIfExists(temp);
        boolean complete = false;
        try {
            InputStream source = context.getAssets().open("sample.wav");
            try {
                copy(source, temp);
            } finally {
                source.close();
            }
            Info info = parse(temp);
            moveIntoPlace(temp, input);
            complete = true;
            return info;
        } finally {
            if (!complete) deleteIfExists(temp);
        }
    }

    /** SAF Uri is used only by ContentResolver and never reaches a shell command. */
    public static Info importWav(Context context, Uri uri) throws IOException {
        if (uri == null) throw new IOException("未选择文件");
        File input = getInputFile(context);
        File temp = sibling(context, TEMP_NAME);
        deleteIfExists(temp);
        boolean complete = false;
        try {
            InputStream source = context.getContentResolver().openInputStream(uri);
            if (source == null) throw new IOException("无法打开所选文档");
            try {
                copy(source, temp);
            } finally {
                source.close();
            }
            Info info = parse(temp);
            moveIntoPlace(temp, input);
            complete = true;
            return info;
        } finally {
            if (!complete) deleteIfExists(temp);
        }
    }

    private static File sibling(Context context, String name) throws IOException {
        return new File(getInputFile(context).getParentFile(), name);
    }

    private static void copy(InputStream source, File destination) throws IOException {
        File parent = destination.getParentFile();
        if (parent != null && !parent.isDirectory() && !parent.mkdirs()) {
            throw new IOException("无法创建应用音频目录");
        }
        FileOutputStream output = new FileOutputStream(destination, false);
        try {
            byte[] buffer = new byte[64 * 1024];
            int count;
            while ((count = source.read(buffer)) != -1) {
                output.write(buffer, 0, count);
            }
            output.getFD().sync();
        } finally {
            output.close();
        }
    }

    private static void moveIntoPlace(File temp, File input) throws IOException {
        if (input.exists() && !input.delete()) {
            throw new IOException("无法替换旧的 direct-input.wav");
        }
        if (!temp.renameTo(input)) {
            // Same-directory fallback for providers/filesystems that reject renameTo.
            InputStream source = new FileInputStream(temp);
            try {
                copy(source, input);
            } finally {
                source.close();
            }
            deleteIfExists(temp);
        }
    }

    private static void deleteIfExists(File file) {
        if (file.exists() && !file.delete()) {
            file.deleteOnExit();
        }
    }

    /** Parses RIFF chunks without assuming that fmt or data is the first chunk. */
    public static Info parse(File file) throws IOException {
        if (file == null || !file.isFile() || file.length() < 12) {
            throw new IOException("不是有效的 WAV 文件");
        }
        RandomAccessFile riff = new RandomAccessFile(file, "r");
        try {
            if (!"RIFF".equals(readFourCc(riff)) || !"WAVE".equals(readFourCcAfterSize(riff))) {
                throw new IOException("不是 RIFF/WAVE 文件");
            }
            long length = riff.length();
            int formatTag = -1;
            int channels = 0;
            int bitsPerSample = 0;
            int blockAlign = 0;
            long sampleRate = 0;
            long byteRate = 0;
            long dataBytes = -1;

            while (riff.getFilePointer() + 8 <= length) {
                String chunk = readFourCc(riff);
                long chunkSize = readU32LE(riff);
                long chunkStart = riff.getFilePointer();
                long next = chunkStart + chunkSize + (chunkSize & 1L);
                if (next < chunkStart || next > length) {
                    throw new IOException("WAV 区块长度损坏：" + chunk);
                }
                if ("fmt ".equals(chunk)) {
                    if (chunkSize < 16) throw new IOException("WAV fmt 区块不完整");
                    formatTag = readU16LE(riff);
                    channels = readU16LE(riff);
                    sampleRate = readU32LE(riff);
                    byteRate = readU32LE(riff);
                    blockAlign = readU16LE(riff);
                    bitsPerSample = readU16LE(riff);
                } else if ("data".equals(chunk)) {
                    dataBytes = chunkSize;
                }
                riff.seek(next);
            }
            if (formatTag < 0) throw new IOException("WAV 缺少 fmt 区块");
            if (dataBytes < 0) throw new IOException("WAV 缺少 data 区块");
            if (channels <= 0 || sampleRate <= 0 || bitsPerSample <= 0 || blockAlign <= 0) {
                throw new IOException("WAV fmt 参数无效");
            }
            long effectiveByteRate = byteRate > 0 ? byteRate : sampleRate * (long) blockAlign;
            if (effectiveByteRate <= 0) throw new IOException("WAV 字节率无效");
            return new Info(formatTag, channels, sampleRate, bitsPerSample,
                    dataBytes, dataBytes / (double) effectiveByteRate);
        } finally {
            riff.close();
        }
    }

    private static String readFourCcAfterSize(RandomAccessFile file) throws IOException {
        readU32LE(file); // RIFF size; chunk bounds below are checked against actual file length.
        return readFourCc(file);
    }

    private static String readFourCc(RandomAccessFile file) throws IOException {
        byte[] id = new byte[4];
        file.readFully(id);
        return new String(id, "US-ASCII");
    }

    private static int readU16LE(RandomAccessFile file) throws IOException {
        int b0 = file.read();
        int b1 = file.read();
        if ((b0 | b1) < 0) throw new IOException("WAV 意外结束");
        return b0 | (b1 << 8);
    }

    private static long readU32LE(RandomAccessFile file) throws IOException {
        long b0 = file.read();
        long b1 = file.read();
        long b2 = file.read();
        long b3 = file.read();
        if (b0 < 0 || b1 < 0 || b2 < 0 || b3 < 0) throw new IOException("WAV 意外结束");
        return b0 | (b1 << 8) | (b2 << 16) | (b3 << 24);
    }
}
