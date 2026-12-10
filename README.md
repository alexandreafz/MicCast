# MicCast

🇺🇸 [English](#english) · 🇧🇷 [Português](#português)

---

## English

### What it is

**MicCast** turns your phone into a **receiver for your computer's microphone**. The Linux
program streams the microphone over the **local network** or **Tailscale**, and the Android app
listens, **changes the microphone gain remotely** and **records** the audio. The Linux program
can also record straight on the PC.

Both have an optional **low-noise filter** (wind, air conditioning, rumble) and **hiss reducer**,
and record to **WAV** (lossless, the default) or **Opus** (compact, ~14 MB per hour).

| Phone (Android) | Computer (Linux) |
|---|---|
| <img src="docs/android-en.png" alt="MicCast app on the phone, listening to the computer" width="300"> | <img src="docs/linux-streaming.png" alt="MicCast window on Linux, Streaming tab" width="400"><br><img src="docs/linux-recording.png" alt="MicCast window on Linux, Recording tab" width="400"> |

### How it works

| Folder | What it is |
|---|---|
| [`linux/`](linux/) | **miccast** program (C++/Qt6): sits in the system tray, streams the microphone, records on the PC and can be controlled from the command line |
| [`app/`](app/) | **MicCast** Android app (Java): listens, controls the microphone gain and records |

The computer captures the microphone with PipeWire/PulseAudio (`parec`) and sends uncompressed
audio (PCM 48 kHz mono, ~770 kbit/s) over HTTP on port **8765**, protected by a **token**. The
phone reconnects by itself if the network drops, trying first the address that worked last and
then the other one (local network or Tailscale).

### 📥 Download (no building needed)

Open the [**latest release**][release] and download, under *Assets*:

**On the computer (Debian/Ubuntu)** — `miccast_….deb`:

1. Install it with a double click in your package installer, or in the terminal:
   ```sh
   sudo apt install ./miccast_*.deb
   ```
2. Open **MicCast** from the applications menu. It stays in the tray; click the icon to see the
   window with the **addresses** and the **token**.
3. If you use a firewall, open port 8765 for the local network and Tailscale (example with `ufw`):
   ```sh
   sudo ufw allow from 192.168.0.0/24 to any port 8765 proto tcp
   sudo ufw allow in on tailscale0 to any port 8765 proto tcp
   ```

Requires Debian 13 (trixie) or newer, or Ubuntu 25.04 or newer, with PipeWire or PulseAudio.

> [!NOTE]
> The Linux version has **only been tested on Debian 13.8** (KDE Plasma, PipeWire). It should work on
> other distributions and versions, but they have not been tested.

**On the phone** — `MicCast-….apk`:

1. Download the `.apk` on your phone and open it. If Android asks, allow it to **install unknown
   apps**.
2. If Play Protect warns you, tap **More details → Install anyway** (the app doesn't come from the
   Play Store).
3. Open **MicCast**, add your computer (name, local network and/or Tailscale address, port and
   token) and tap **Save and test**.

Requires Android 10 or newer. The app only talks to the computers you add; it collects no data.

### Using it

**On the phone**

- **Server**: pick the computer at the top of the screen. You can save several (**Edit** button).
- **▶ Listen**: keeps playing with the screen off (notification with *Record* and *Turn off*).
  "When tapping Listen" can **unmute** and **start at 0% gain** on the computer.
- **Gain**: slider from 0 to 150% and −5/+5 buttons; **Mute**.
- **Low-noise filter** and **Hiss reducer**: Off, Light, Medium or Strong. They apply to what you
  hear and to the recording.
- **● Record**: WAV or Opus in `Recordings/MicCast` (Android 12+) or `Music/MicCast`. If the app
  is closed midway, the file is still playable. You can record with the phone's sound off.
- For long recordings with the screen off, set MicCast (and Tailscale, if you use it) to
  **Unrestricted** battery usage (Settings → Apps → Battery).

**On the computer**

- **Microphone** (top of the window): gain and mute, for streaming and recording.
- **Streaming tab**: turn on/off, who is listening, addresses, port and token.
- **Recording tab**: record on the PC with the same filters as the app, WAV or Opus format,
  folder (default `~/Music/MicCast`).
- **Tray**: a small red dot on the icon while recording; a badge with the number of phones
  listening. Menu: stream, record, start the server on launch, icon, window options.
- **Command line**: see [below](#command-line-linux).

The interface is in English or Brazilian Portuguese, following the system language (on Linux,
force one with `MICCAST_IDIOMA=en` or `MICCAST_IDIOMA=pt`).

### Command line (Linux)

Full help: `miccast --help` and `man miccast`. Every option also has a Portuguese name.

| Option | What it does |
|---|---|
| `--status` | Shows the microphone (gain, mute), the recording (running? time, file, format, filters, folder) and streaming |
| `--gain N` (`--potencia`) | Microphone gain, from 0 to 150 (%) |
| `--filter LEVEL` (`--filtro`) | Low-noise filter (wind, air, rumble): `off`, `light`, `medium`, `strong` (or 0–3) |
| `--denoise LEVEL` (`--redutor`) | Hiss reducer: `off`, `light`, `medium`, `strong` (or 0–3) |
| `--record` (`--gravar`) | Starts recording on the PC right away, with the format, filters and folder of the Recording tab |
| `--hidden` (`--oculto`) | Starts only in the tray, without opening the window |
| `-h`, `--help` / `-v`, `--version` | Help / version |

- **MicCast running:** the options apply right away (even to a recording in progress), and the window
  follows. Running `miccast` again never opens a second copy.
- **MicCast not running:** `--status`, `--gain`, `--filter` and `--denoise` only show or save the
  settings, without opening a window. `--record` starts MicCast already recording.
- **Without a display (e.g. over SSH):** a plain `miccast` runs only the server and recording, with no
  window or tray.

```sh
miccast --status                                        # how everything is
miccast --gain 20 --filter strong --denoise medium      # adjust (applies right away)
miccast --record                                        # start recording now
miccast --filter strong --denoise medium --record       # adjust and record in one go

# over SSH: keep it running after you log out
systemd-run --user --unit=miccast miccast               # start (opens on the desktop if someone is logged in)
systemd-run --user --unit=miccast miccast --record      # start already recording
systemctl --user stop miccast                           # stop (closes the recording properly)
```

Exit codes: 0 = OK, 1 = could not change the gain, 2 = invalid option value.

### Building from source

**Linux — Debian/Ubuntu** (builds the `.deb`):

```sh
sudo apt install build-essential cmake qt6-base-dev qt6-svg-dev libopus-dev libogg-dev \
                 pkg-config pulseaudio-utils dpkg-dev
linux/packaging/build-deb.sh          # -> linux/dist/miccast_<version>-1_amd64.deb
sudo apt install ./linux/dist/miccast_*.deb
```

**Linux — any distribution** (CMake): requires Qt 6 (Widgets, Network, Svg), libopus, libogg and
`parec`/`pactl` (PipeWire or PulseAudio).

```sh
cmake -S linux -B build -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/usr
cmake --build build -j$(nproc)
sudo cmake --install build
```

**Android** (JDK 17 and Android SDK 35):

```sh
./gradlew assembleRelease        # -> app/build/outputs/apk/release/
```

To sign with your own key, create `keystore/miccast.jks` and `keystore/keystore.properties`
(`storePassword=…` and `keyAlias=…`); without them the APK is unsigned.

### ☕ Support the project

If MicCast helped you, consider buying me a coffee:

<a href="https://buymeacoffee.com/alexandreafz"><img src="https://cdn.buymeacoffee.com/buttons/v2/default-yellow.png" alt="Buy me a coffee" height="60" width="217"></a>

**Author:** Alexandre Ferreira — [github.com/alexandreafz/alexandreafz](https://github.com/alexandreafz/alexandreafz)

**License:** [MIT](LICENSE). Tailscale is a trademark of Tailscale Inc.; Android is a trademark of
Google LLC. MicCast is not affiliated with any of these companies.

---

## Português

### O que é

O **MicCast** transforma o celular num **receptor do microfone do computador**. O programa do
Linux transmite o microfone pela **rede local** ou pelo **Tailscale**, e o app do Android ouve,
**ajusta a potência do microfone à distância** e **grava** o áudio. O programa do Linux também
grava direto no PC.

Os dois têm **filtro de ruído grave** (vento, ar-condicionado, ronco) e **redutor de chiado**
opcionais, e gravam em **WAV** (sem perda, padrão) ou **Opus** (compacto, ~14 MB por hora).

| Celular (Android) | Computador (Linux) |
|---|---|
| <img src="docs/android-pt.png" alt="App MicCast no celular, ouvindo o computador" width="300"> | <img src="docs/linux-transmissao.png" alt="Janela do MicCast no Linux, aba Transmissão" width="400"><br><img src="docs/linux-gravacao.png" alt="Janela do MicCast no Linux, aba Gravação" width="400"> |

### Como funciona

| Pasta | O que é |
|---|---|
| [`linux/`](linux/) | Programa **miccast** (C++/Qt6): fica na bandeja do sistema, transmite o microfone, grava no PC e pode ser controlado pela linha de comando |
| [`app/`](app/) | App Android **MicCast** (Java): ouve, controla a potência do microfone e grava |

O computador captura o microfone com o PipeWire/PulseAudio (`parec`) e envia o áudio sem
compressão (PCM 48 kHz mono, ~770 kbit/s) por HTTP na porta **8765**, protegido por um
**token**. O celular reconecta sozinho se a rede cair, tentando primeiro o endereço que
funcionou por último e depois o outro (rede local ou Tailscale).

### 📥 Baixar (sem compilar)

Abra a [**última versão**][release] e baixe em *Assets*:

**No computador (Debian/Ubuntu)** — `miccast_….deb`:

1. Instale com dois cliques no instalador de pacotes, ou no terminal:
   ```sh
   sudo apt install ./miccast_*.deb
   ```
2. Abra **MicCast** no menu de aplicativos. Ele fica só na bandeja; clique no ícone para ver a
   janela com os **endereços** e o **token**.
3. Se você usa firewall, libere a porta 8765 para a rede local e o Tailscale (exemplo com `ufw`):
   ```sh
   sudo ufw allow from 192.168.0.0/24 to any port 8765 proto tcp
   sudo ufw allow in on tailscale0 to any port 8765 proto tcp
   ```

Requer Debian 13 (trixie) ou mais novo, ou Ubuntu 25.04 ou mais novo, com PipeWire ou PulseAudio.

> [!NOTE]
> A versão para Linux **só foi testada no Debian 13.8** (KDE Plasma, PipeWire). Em outras
> distribuições e versões deve funcionar, mas não foi testada.

**No celular** — `MicCast-….apk`:

1. Baixe o `.apk` no celular e abra o arquivo. Se o Android pedir, permita **instalar apps
   desconhecidos**.
2. Se o Play Protect avisar, toque em **Mais detalhes → Instalar mesmo assim** (o app não vem
   da Play Store).
3. Abra o **MicCast**, cadastre o computador (nome, endereço na rede local e/ou no Tailscale,
   porta e token) e toque em **Salvar e testar**.

Requer Android 10 ou mais novo. O app só conversa com os computadores que você cadastrar; não
coleta dados.

### Uso

**No celular**

- **Servidor**: escolha o computador no topo da tela. Dá para salvar vários (botão **Editar**).
- **▶ Ouvir**: continua tocando com a tela apagada (notificação com *Gravar* e *Desligar*).
  "Ao tocar em Ouvir" pode **tirar o mudo** e **começar com potência 0%** no computador.
- **Potência**: barra de 0 a 150% e botões −5/+5; **Mudo**.
- **Filtro de ruído grave** e **Redutor de chiado**: Desligado, Leve, Médio ou Forte. Valem para
  o que se ouve e para a gravação.
- **● Gravar**: WAV ou Opus em `Recordings/MicCast` (Android 12+) ou `Music/MicCast`. Se o app
  for fechado no meio, o arquivo continua tocável. Dá para gravar com o som do celular desligado.
- Para gravações longas com a tela apagada, deixe o MicCast (e o Tailscale, se usar) com a
  bateria em **Sem restrições** (Configurações → Apps → Bateria).

**No computador**

- **Microfone** (topo da janela): potência e mudo, para a transmissão e para a gravação.
- **Aba Transmissão**: ligar/desligar, quem está ouvindo, endereços, porta e token.
- **Aba Gravação**: gravar no PC com os mesmos filtros do app, formato WAV ou Opus, pasta
  (padrão `~/Música/MicCast`).
- **Bandeja**: um pontinho vermelho no ícone enquanto grava; bolinha com o número de celulares
  ouvindo. Menu: transmitir, gravar, ligar o servidor ao iniciar, ícone, opções da janela.
- **Linha de comando**: veja [abaixo](#linha-de-comando-linux).

A interface fica em português ou inglês, conforme o idioma do sistema (no Linux, para forçar:
`MICCAST_IDIOMA=pt` ou `MICCAST_IDIOMA=en`).

### Linha de comando (Linux)

Ajuda completa: `miccast --help` e `man miccast`. Toda opção também tem um nome em inglês.

| Opção | O que faz |
|---|---|
| `--status` | Mostra o microfone (potência, mudo), a gravação (gravando? tempo, arquivo, formato, filtros, pasta) e a transmissão |
| `--potencia N` (`--gain`) | Potência do microfone, de 0 a 150 (%) |
| `--filtro NÍVEL` (`--filter`) | Filtro de ruído grave (vento, ar, ronco): `desligado`, `leve`, `medio`, `forte` (ou 0–3) |
| `--redutor NÍVEL` (`--denoise`) | Redutor de chiado: `desligado`, `leve`, `medio`, `forte` (ou 0–3) |
| `--gravar` (`--record`) | Já começa a gravar no PC, com o formato, os filtros e a pasta da aba Gravação |
| `--oculto` (`--hidden`) | Inicia só na bandeja, sem abrir a janela |
| `-h`, `--help` / `-v`, `--version` | Ajuda / versão |

- **MicCast aberto:** as opções valem na hora (inclusive numa gravação em andamento), e a janela
  acompanha. Rodar `miccast` de novo nunca abre uma segunda cópia.
- **MicCast fechado:** `--status`, `--potencia`, `--filtro` e `--redutor` só consultam ou salvam a
  configuração, sem abrir janela. `--gravar` abre o MicCast já gravando.
- **Sem tela (ex.: pela SSH):** um simples `miccast` roda só o servidor e a gravação, sem janela nem
  bandeja.

```sh
miccast --status                                        # como está tudo
miccast --potencia 20 --filtro forte --redutor medio    # ajustar (vale na hora)
miccast --gravar                                        # começar a gravar agora
miccast --filtro forte --redutor medio --gravar         # ajustar e gravar de uma vez

# pela SSH: continuar rodando depois de sair
systemd-run --user --unit=miccast miccast               # iniciar (abre na área de trabalho se houver alguém logado)
systemd-run --user --unit=miccast miccast --gravar      # iniciar já gravando
systemctl --user stop miccast                           # parar (fecha a gravação direito)
```

Códigos de saída: 0 = OK, 1 = não foi possível mudar a potência, 2 = valor de opção inválido.

### Compilar a partir do código

**Linux — Debian/Ubuntu** (gera o `.deb`):

```sh
sudo apt install build-essential cmake qt6-base-dev qt6-svg-dev libopus-dev libogg-dev \
                 pkg-config pulseaudio-utils dpkg-dev
linux/packaging/build-deb.sh          # -> linux/dist/miccast_<versão>-1_amd64.deb
sudo apt install ./linux/dist/miccast_*.deb
```

**Linux — qualquer distribuição** (CMake): requer Qt 6 (Widgets, Network, Svg), libopus, libogg e
`parec`/`pactl` (PipeWire ou PulseAudio).

```sh
cmake -S linux -B build -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/usr
cmake --build build -j$(nproc)
sudo cmake --install build
```

**Android** (JDK 17 e Android SDK 35):

```sh
./gradlew assembleRelease        # -> app/build/outputs/apk/release/
```

Para assinar com a sua chave, crie `keystore/miccast.jks` e `keystore/keystore.properties`
(`storePassword=…` e `keyAlias=…`); sem eles o APK sai sem assinatura.

### ☕ Apoie o projeto

Se o MicCast te ajudou, considere me pagar um café:

<a href="https://buymeacoffee.com/alexandreafz"><img src="https://cdn.buymeacoffee.com/buttons/v2/default-yellow.png" alt="Me pague um café" height="60" width="217"></a>

**Autor:** Alexandre Ferreira — [github.com/alexandreafz/alexandreafz](https://github.com/alexandreafz/alexandreafz)

**Licença:** [MIT](LICENSE). Tailscale é marca da Tailscale Inc.; Android é marca do Google LLC.
O MicCast não é afiliado a nenhuma dessas empresas.

[release]: https://github.com/alexandreafz/MicCast/releases/latest
