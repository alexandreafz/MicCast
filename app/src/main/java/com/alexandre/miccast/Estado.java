package com.alexandre.miccast;

import android.net.Uri;

/** Estado compartilhado entre o serviço e a tela (lido pela tela a cada 200 ms). */
final class Estado {
    private Estado() {}

    static volatile boolean rodando;      // serviço ligado (ouvindo ou tentando)
    static volatile boolean conectado;    // recebendo áudio agora
    static volatile String mensagem = "Parado";
    static volatile String enderecoBom;   // último endereço que respondeu
    static volatile float nivel;          // pico do último bloco, 0..1

    static volatile boolean querGravar;   // usuário pediu gravação
    static volatile long inicioGravacao;  // System.currentTimeMillis()
    static volatile long bytesGravados;
    static volatile String nomeGravacao;  // arquivo em andamento
    static volatile String ultimaGravacao;
    static volatile Uri uriUltimaGravacao;
}
