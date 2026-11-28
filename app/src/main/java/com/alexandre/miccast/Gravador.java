package com.alexandre.miccast;

import android.content.ContentResolver;
import android.content.ContentValues;
import android.content.Context;
import android.net.Uri;
import android.os.Build;
import android.os.Environment;
import android.os.ParcelFileDescriptor;
import android.provider.MediaStore;

import java.io.FileOutputStream;
import java.io.IOException;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.nio.channels.FileChannel;
import java.text.SimpleDateFormat;
import java.util.Date;
import java.util.Locale;

/**
 * Grava WAV (PCM 16 bits) em Gravações/MicCast (Music/MicCast no Android 10–11).
 * O cabeçalho é atualizado a cada 2 s: se o app morrer, o arquivo continua tocável.
 */
final class Gravador {
    static String pasta() {
        return (Build.VERSION.SDK_INT >= 31 ? Environment.DIRECTORY_RECORDINGS : Environment.DIRECTORY_MUSIC)
                + "/MicCast";
    }

    final String nome;
    final Uri uri;
    final int taxa, canais;
    private final ParcelFileDescriptor pfd;
    private final FileOutputStream fos;
    private final FileChannel canal;
    private long dados;
    private long ultimoCabecalho;

    Gravador(Context c, int taxa, int canais) throws IOException {
        this.taxa = taxa;
        this.canais = canais;
        nome = "MicCast-" + new SimpleDateFormat("yyyy-MM-dd-HHmmss", Locale.US).format(new Date()) + ".wav";
        ContentResolver cr = c.getContentResolver();
        ContentValues v = new ContentValues();
        v.put(MediaStore.MediaColumns.DISPLAY_NAME, nome);
        v.put(MediaStore.MediaColumns.MIME_TYPE, "audio/x-wav");
        v.put(MediaStore.MediaColumns.RELATIVE_PATH, pasta());
        Uri u = cr.insert(MediaStore.Audio.Media.getContentUri(MediaStore.VOLUME_EXTERNAL_PRIMARY), v);
        if (u == null) throw new IOException("não foi possível criar o arquivo");
        uri = u;
        pfd = cr.openFileDescriptor(u, "rw");
        if (pfd == null) throw new IOException("não foi possível abrir o arquivo");
        fos = new FileOutputStream(pfd.getFileDescriptor());
        canal = fos.getChannel();
        canal.write(cabecalho(0));
        ultimoCabecalho = System.currentTimeMillis();
    }

    void escrever(byte[] b, int n) throws IOException {
        ByteBuffer bb = ByteBuffer.wrap(b, 0, n);
        while (bb.hasRemaining()) canal.write(bb);
        dados += n;
        long agora = System.currentTimeMillis();
        if (agora - ultimoCabecalho > 2000) {
            canal.write(cabecalho(dados), 0);   // escrita posicional: não move o ponteiro
            ultimoCabecalho = agora;
        }
    }

    long bytes() { return dados; }

    void fechar() {
        try {
            canal.write(cabecalho(dados), 0);
            canal.force(true);
        } catch (IOException ignored) {
        }
        try { fos.close(); } catch (IOException ignored) { }
        try { pfd.close(); } catch (IOException ignored) { }
    }

    private ByteBuffer cabecalho(long tamDados) {
        long d = Math.min(tamDados, 0xFFFFFFFFL - 36);
        ByteBuffer h = ByteBuffer.allocate(44).order(ByteOrder.LITTLE_ENDIAN);
        h.put(new byte[]{'R', 'I', 'F', 'F'}).putInt((int) (36 + d));
        h.put(new byte[]{'W', 'A', 'V', 'E', 'f', 'm', 't', ' '}).putInt(16);
        h.putShort((short) 1).putShort((short) canais).putInt(taxa).putInt(taxa * canais * 2);
        h.putShort((short) (canais * 2)).putShort((short) 16);
        h.put(new byte[]{'d', 'a', 't', 'a'}).putInt((int) d);
        h.flip();
        return h;
    }
}
