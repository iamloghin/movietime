package app.stremioorigin.tv;

import android.media.MediaCodec;
import android.media.MediaExtractor;
import android.media.MediaFormat;

import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.util.concurrent.atomic.AtomicBoolean;

/* A short decoded audio window for subtitle Auto-Sync. Header: u16 channels, u32 sampleRate, then s16le PCM.
   Remote HTTP / Debrid URLs can block MediaExtractor.setDataSource with no timeout of its own, so the open
   runs on a helper thread and is abandoned after OPEN_MS. Decode itself is capped at DECODE_MS. Every
   exception, EOF and 0-sample path returns null so the native Auto-Sync pass can leave "Syncing". */
final class AudioTap {
    static final long OPEN_MS = 4000;
    static final long DECODE_MS = 10000;

    static byte[] window(String url, double startSec, double durSec) {
        if (url == null || url.isEmpty() || durSec <= 0) return null;
        MediaExtractor ex = new MediaExtractor();
        MediaCodec codec = null;
        try {
            if (!openSource(ex, url, OPEN_MS)) return null;
            int track = -1; MediaFormat fmt = null;
            int ntr = 0;
            try { ntr = ex.getTrackCount(); } catch (Throwable t) { return null; }
            for (int i = 0; i < ntr; i++) {
                MediaFormat f = ex.getTrackFormat(i);
                String mime = f.getString(MediaFormat.KEY_MIME);
                if (mime != null && mime.startsWith("audio/")) { track = i; fmt = f; break; }
            }
            if (track < 0 || fmt == null) return null;
            ex.selectTrack(track);
            long startUs = (long) (Math.max(0, startSec) * 1_000_000.0);
            ex.seekTo(startUs, MediaExtractor.SEEK_TO_PREVIOUS_SYNC);
            String mime = fmt.getString(MediaFormat.KEY_MIME);
            if (mime == null) return null;
            codec = MediaCodec.createDecoderByType(mime);
            codec.configure(fmt, null, null, 0);
            codec.start();
            int ch = fmt.containsKey(MediaFormat.KEY_CHANNEL_COUNT) ? fmt.getInteger(MediaFormat.KEY_CHANNEL_COUNT) : 2;
            int rate = fmt.containsKey(MediaFormat.KEY_SAMPLE_RATE) ? fmt.getInteger(MediaFormat.KEY_SAMPLE_RATE) : 48000;
            if (rate < 8000) rate = 48000;
            if (ch < 1) ch = 1;
            int want = (int) Math.min(rate * durSec * ch, rate * 30.0 * Math.max(ch, 1));
            short[] pcm = new short[Math.max(want, 1024)];
            int got = 0; boolean inEos = false, outEos = false;
            MediaCodec.BufferInfo info = new MediaCodec.BufferInfo();
            long deadline = System.currentTimeMillis() + DECODE_MS;
            while (!outEos && got < pcm.length) {
                long left = deadline - System.currentTimeMillis();
                if (left <= 0) break;
                int waitUs = (int) Math.min(5000, Math.max(1, left * 1000));
                if (!inEos) {
                    int ix = codec.dequeueInputBuffer(waitUs);
                    if (ix >= 0) {
                        ByteBuffer buf = codec.getInputBuffer(ix);
                        int n = buf != null ? ex.readSampleData(buf, 0) : -1;
                        if (n < 0) { codec.queueInputBuffer(ix, 0, 0, 0, MediaCodec.BUFFER_FLAG_END_OF_STREAM); inEos = true; }
                        else { codec.queueInputBuffer(ix, 0, n, ex.getSampleTime(), 0); ex.advance(); }
                    }
                }
                int ox = codec.dequeueOutputBuffer(info, waitUs);
                if (ox >= 0) {
                    ByteBuffer out = codec.getOutputBuffer(ox);
                    if (out != null && info.size > 0) {
                        out.position(info.offset); out.limit(info.offset + info.size);
                        out.order(ByteOrder.LITTLE_ENDIAN);
                        while (out.remaining() >= 2 && got < pcm.length) pcm[got++] = out.getShort();
                    }
                    codec.releaseOutputBuffer(ox, false);
                    if ((info.flags & MediaCodec.BUFFER_FLAG_END_OF_STREAM) != 0) outEos = true;
                } else if (ox == MediaCodec.INFO_OUTPUT_FORMAT_CHANGED) {
                    MediaFormat of = codec.getOutputFormat();
                    if (of.containsKey(MediaFormat.KEY_CHANNEL_COUNT)) ch = of.getInteger(MediaFormat.KEY_CHANNEL_COUNT);
                    if (of.containsKey(MediaFormat.KEY_SAMPLE_RATE)) rate = of.getInteger(MediaFormat.KEY_SAMPLE_RATE);
                }
            }
            if (got <= 0 || got < rate / 4) return null;
            byte[] raw = new byte[8 + got * 2];
            raw[0] = (byte) (ch & 0xff); raw[1] = (byte) ((ch >> 8) & 0xff);
            raw[2] = (byte) (rate & 0xff); raw[3] = (byte) ((rate >> 8) & 0xff);
            raw[4] = (byte) ((rate >> 16) & 0xff); raw[5] = (byte) ((rate >> 24) & 0xff);
            ByteBuffer bb = ByteBuffer.wrap(raw, 8, got * 2).order(ByteOrder.LITTLE_ENDIAN);
            for (int i = 0; i < got; i++) bb.putShort(pcm[i]);
            return raw;
        } catch (Throwable t) {
            return null;
        } finally {
            try { if (codec != null) { codec.stop(); codec.release(); } } catch (Throwable ignored) { }
            try { ex.release(); } catch (Throwable ignored) { }
        }
    }

    /* Local files open on this thread. HTTP(S) opens on a helper so a stalled Debrid host cannot pin the caller. */
    private static boolean openSource(final MediaExtractor ex, final String url, long timeoutMs) {
        if (url.startsWith("/") || url.startsWith("file:")) {
            try { ex.setDataSource(url); return true; } catch (Throwable t) { return false; }
        }
        final AtomicBoolean ok = new AtomicBoolean(false);
        Thread opener = new Thread(new Runnable() {
            public void run() {
                try { ex.setDataSource(url); ok.set(true); }
                catch (Throwable ignored) { }
            }
        }, "audio-tap-open");
        opener.setDaemon(true);
        opener.start();
        try { opener.join(timeoutMs); } catch (InterruptedException ignored) { }
        if (ok.get()) return true;
        try { ex.release(); } catch (Throwable ignored) { }
        try { opener.join(250); } catch (InterruptedException ignored) { }
        return false;
    }
}
