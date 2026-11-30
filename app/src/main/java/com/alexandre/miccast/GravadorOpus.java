package com.alexandre.miccast;

import android.content.ContentResolver;
import android.content.ContentValues;
import android.content.Context;
import android.media.MediaCodec;
import android.media.MediaFormat;
import android.media.MediaMuxer;
import android.net.Uri;
import android.os.ParcelFileDescriptor;
import android.provider.MediaStore;

import java.io.IOException;
import java.nio.ByteBuffer;
import java.text.SimpleDateFormat;
import java.util.Date;
import java.util.Locale;

/**
 * Grava Ogg Opus (~32 kbit/s por canal, ~14 MB por hora em mono) com o codificador do próprio
 * Android (10+). Mesma pasta do WAV. O Ogg é gravado em páginas: se o app morrer, o arquivo
 * toca até perto do ponto da queda. O WAV continua no Gravador.java, sem mudança.
 */
final class GravadorOpus {
    static final int BITRATE_POR_CANAL = 32000;

    final String nome;
    final Uri uri;
    final int taxa, canais;
    private final ParcelFileDescriptor pfd;
    private final MediaCodec codec;
    private final MediaMuxer muxer;
    private final MediaCodec.BufferInfo info = new MediaCodec.BufferInfo();
    private int trilha = -1;
    private boolean muxerIniciado;
    private long amostras, bytes;
    private final String erroCodificador;

    GravadorOpus(Context c, int taxa, int canais) throws IOException {
        this.taxa = taxa;
        this.canais = canais;
        erroCodificador = c.getString(R.string.codificador_opus, "%s");
        nome = "MicCast-" + new SimpleDateFormat("yyyy-MM-dd-HHmmss", Locale.US).format(new Date()) + ".ogg";
        ContentResolver cr = c.getContentResolver();
        ContentValues v = new ContentValues();
        v.put(MediaStore.MediaColumns.DISPLAY_NAME, nome);
        v.put(MediaStore.MediaColumns.MIME_TYPE, "audio/ogg");
        v.put(MediaStore.MediaColumns.RELATIVE_PATH, Gravador.pasta());
        Uri u = cr.insert(MediaStore.Audio.Media.getContentUri(MediaStore.VOLUME_EXTERNAL_PRIMARY), v);
        if (u == null) throw new IOException(c.getString(R.string.erro_criar_arquivo));
        uri = u;
        pfd = cr.openFileDescriptor(u, "rw");
        if (pfd == null) throw new IOException(c.getString(R.string.erro_abrir_arquivo));
        try {
            muxer = new MediaMuxer(pfd.getFileDescriptor(), MediaMuxer.OutputFormat.MUXER_OUTPUT_OGG);
            MediaFormat f = MediaFormat.createAudioFormat(MediaFormat.MIMETYPE_AUDIO_OPUS, taxa, canais);
            f.setInteger(MediaFormat.KEY_BIT_RATE, BITRATE_POR_CANAL * canais);
            codec = MediaCodec.createEncoderByType(MediaFormat.MIMETYPE_AUDIO_OPUS);
            codec.configure(f, null, null, MediaCodec.CONFIGURE_FLAG_ENCODE);
            codec.start();
        } catch (IOException | RuntimeException e) {
            pfd.close();
            cr.delete(u, null, null);
            throw new IOException(c.getString(R.string.opus_nao_suportado, String.valueOf(e.getMessage())));
        }
    }

    void escrever(byte[] b, int n) throws IOException {
        try {
            int pos = 0;
            while (pos < n) {
                int i = codec.dequeueInputBuffer(10_000);
                if (i < 0) {
                    drenar(false);
                    continue;
                }
                ByteBuffer in = codec.getInputBuffer(i);
                in.clear();
                int k = Math.min(in.remaining(), n - pos);
                k -= k % (2 * canais);   // sempre quadros inteiros
                in.put(b, pos, k);
                codec.queueInputBuffer(i, 0, k, amostras * 1_000_000L / taxa, 0);
                amostras += k / (2 * canais);
                pos += k;
                drenar(false);
            }
        } catch (RuntimeException e) {
            throw new IOException(String.format(erroCodificador, e.getMessage()));
        }
    }

    /** Passa ao muxer o que o codificador já produziu. */
    private void drenar(boolean fim) {
        int vazias = 0;
        while (true) {
            int o = codec.dequeueOutputBuffer(info, fim ? 10_000 : 0);
            if (o == MediaCodec.INFO_TRY_AGAIN_LATER) {
                if (!fim || ++vazias > 200) return;   // no fim espera até ~2 s
                continue;
            }
            if (o == MediaCodec.INFO_OUTPUT_FORMAT_CHANGED) {
                trilha = muxer.addTrack(codec.getOutputFormat());
                muxer.start();
                muxerIniciado = true;
                continue;
            }
            if (o < 0) continue;
            ByteBuffer out = codec.getOutputBuffer(o);
            boolean config = (info.flags & MediaCodec.BUFFER_FLAG_CODEC_CONFIG) != 0;
            if (!config && info.size > 0 && muxerIniciado && out != null) {
                out.position(info.offset);
                out.limit(info.offset + info.size);
                muxer.writeSampleData(trilha, out, info);
                bytes += info.size;
            }
            codec.releaseOutputBuffer(o, false);
            if ((info.flags & MediaCodec.BUFFER_FLAG_END_OF_STREAM) != 0) return;
        }
    }

    long bytes() { return bytes; }

    void fechar() {
        try {
            int i = codec.dequeueInputBuffer(100_000);
            if (i >= 0)
                codec.queueInputBuffer(i, 0, 0, amostras * 1_000_000L / taxa, MediaCodec.BUFFER_FLAG_END_OF_STREAM);
            drenar(true);
        } catch (RuntimeException ignored) {
        }
        try { codec.stop(); } catch (RuntimeException ignored) { }
        codec.release();
        try {
            if (muxerIniciado) muxer.stop();
        } catch (RuntimeException ignored) {
        }
        try { muxer.release(); } catch (RuntimeException ignored) { }
        try { pfd.close(); } catch (IOException ignored) { }
    }
}
