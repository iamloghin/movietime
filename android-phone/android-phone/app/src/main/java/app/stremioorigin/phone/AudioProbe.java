package app.stremioorigin.phone;

import android.media.MediaCodec;
import android.media.MediaExtractor;
import android.media.MediaFormat;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.util.HashMap;

/* A short window of the film's soundtrack, decoded beside libVLC so playback is not interrupted.
   Auto-sync uses it when the file has no text subtitle to line up with. */
public final class AudioProbe {
    private static volatile int gen, state; /* 0 idle, 1 running, 2 ready, 3 failed */
    private static short[] pcm;
    private static int frames, channels, rate;
    private static double t0;

    public static synchronized void start(String url, double startSec, double durSec) {
        cancel();
        final int g = ++gen;
        state = 1; pcm = null; frames = 0; channels = 0; rate = 0; t0 = startSec;
        final String u = url; final double s = startSec, d = durSec > 8 ? durSec : 8;
        Thread th = new Thread(() -> run(g, u, s, d), "audio-probe");
        th.start();
    }
    public static int poll() { return state == 2 ? 1 : state == 3 ? -1 : state == 1 ? 0 : -1; }
    public static synchronized short[] take() { short[] p = pcm; pcm = null; if (state == 2) state = 0; return p; }
    public static synchronized int[] meta() { return new int[] { frames, channels, rate, (int) Math.round(t0 * 1000) }; }
    public static synchronized void cancel() { gen++; state = 0; pcm = null; }

    private static void run(int g, String url, double startSec, double durSec) {
        MediaExtractor ex = null; MediaCodec dec = null;
        try {
            if (url == null || url.isEmpty()) throw new Exception("no url");
            ex = new MediaExtractor();
            if (url.startsWith("file:")) {
                String path = url.startsWith("file://") ? url.substring(7) : url.substring(5);
                ex.setDataSource(path);
            } else {
                HashMap<String, String> h = new HashMap<>();
                h.put("User-Agent", "StremioOrigin/0.1 (Android; phone)");
                ex.setDataSource(url, h);
            }
            int track = -1; MediaFormat fmt = null;
            for (int i = 0; i < ex.getTrackCount(); i++) {
                MediaFormat f = ex.getTrackFormat(i);
                String mime = f.getString(MediaFormat.KEY_MIME);
                if (mime != null && mime.startsWith("audio/")) { track = i; fmt = f; break; }
            }
            if (track < 0 || fmt == null) throw new Exception("no audio");
            ex.selectTrack(track);
            long startUs = (long) (startSec * 1000000.0);
            ex.seekTo(startUs, MediaExtractor.SEEK_TO_PREVIOUS_SYNC);
            String mime = fmt.getString(MediaFormat.KEY_MIME);
            dec = MediaCodec.createDecoderByType(mime);
            dec.configure(fmt, null, null, 0);
            dec.start();
            int srcRate = fmt.containsKey(MediaFormat.KEY_SAMPLE_RATE) ? fmt.getInteger(MediaFormat.KEY_SAMPLE_RATE) : 48000;
            int ch = fmt.containsKey(MediaFormat.KEY_CHANNEL_COUNT) ? fmt.getInteger(MediaFormat.KEY_CHANNEL_COUNT) : 2;
            if (ch < 1) ch = 1; if (ch > 8) ch = 8;
            int outRate = 16000;
            int want = (int) Math.ceil(durSec * outRate);
            short[] acc = new short[want * ch];
            int got = 0; boolean inEos = false, outEos = false;
            MediaCodec.BufferInfo info = new MediaCodec.BufferInfo();
            long firstUs = -1; int pcmEnc = 2; /* 2 = 16-bit, 4 = float */
            long deadline = System.nanoTime() + 9000000000L;
            while (!outEos && got < want && g == gen && System.nanoTime() < deadline) {
                if (!inEos) {
                    int ix = dec.dequeueInputBuffer(8000);
                    if (ix >= 0) {
                        ByteBuffer buf = dec.getInputBuffer(ix);
                        int n = buf != null ? ex.readSampleData(buf, 0) : -1;
                        long pts = ex.getSampleTime();
                        if (n < 0 || pts > startUs + (long) ((durSec + 1.5) * 1000000.0)) {
                            dec.queueInputBuffer(ix, 0, 0, 0, MediaCodec.BUFFER_FLAG_END_OF_STREAM); inEos = true;
                        } else {
                            dec.queueInputBuffer(ix, 0, n, pts, 0); ex.advance();
                        }
                    }
                }
                int ox = dec.dequeueOutputBuffer(info, 8000);
                if (ox == MediaCodec.INFO_OUTPUT_FORMAT_CHANGED) {
                    MediaFormat of = dec.getOutputFormat();
                    if (of.containsKey(MediaFormat.KEY_SAMPLE_RATE)) srcRate = of.getInteger(MediaFormat.KEY_SAMPLE_RATE);
                    if (of.containsKey(MediaFormat.KEY_CHANNEL_COUNT)) { ch = of.getInteger(MediaFormat.KEY_CHANNEL_COUNT); if (ch < 1) ch = 1; if (ch > 8) ch = 8; acc = new short[want * ch]; got = 0; }
                    if (of.containsKey(MediaFormat.KEY_PCM_ENCODING)) pcmEnc = of.getInteger(MediaFormat.KEY_PCM_ENCODING);
                } else if (ox >= 0) {
                    ByteBuffer out = dec.getOutputBuffer(ox);
                    if (out != null && info.size > 0 && (info.flags & MediaCodec.BUFFER_FLAG_CODEC_CONFIG) == 0) {
                        if (firstUs < 0) firstUs = info.presentationTimeUs;
                        if (info.presentationTimeUs + 20000 >= startUs) {
                            out.position(info.offset); out.limit(info.offset + info.size); out.order(ByteOrder.nativeOrder());
                            int bytesPer = pcmEnc == 4 ? 4 : 2;
                            int samples = info.size / bytesPer; int fr = samples / ch;
                            int step = Math.max(1, srcRate / outRate);
                            for (int f = 0; f < fr && got < want; f += step) {
                                for (int c = 0; c < ch; c++) {
                                    int at = (f * ch + c) * bytesPer;
                                    short v;
                                    if (pcmEnc == 4) { float x = out.getFloat(info.offset + at); if (x > 1) x = 1; if (x < -1) x = -1; v = (short) Math.round(x * 32767); }
                                    else v = out.getShort(info.offset + at);
                                    acc[got * ch + c] = v;
                                }
                                got++;
                            }
                        }
                    }
                    dec.releaseOutputBuffer(ox, false);
                    if ((info.flags & MediaCodec.BUFFER_FLAG_END_OF_STREAM) != 0) outEos = true;
                }
            }
            if (g != gen) return;
            if (got < outRate) { state = 3; return; }
            short[] cut = new short[got * ch];
            System.arraycopy(acc, 0, cut, 0, cut.length);
            synchronized (AudioProbe.class) {
                if (g != gen) return;
                pcm = cut; frames = got; channels = ch; rate = outRate;
                t0 = firstUs > 0 ? firstUs / 1000000.0 : startSec;
                if (t0 < startSec - 0.5) t0 = startSec;
                state = 2;
            }
        } catch (Throwable e) {
            android.util.Log.i("StremioOrigin", "[sync] audio probe: " + e);
            if (g == gen) state = 3;
        } finally {
            try { if (dec != null) { dec.stop(); dec.release(); } } catch (Throwable e) { }
            try { if (ex != null) ex.release(); } catch (Throwable e) { }
        }
    }
}
