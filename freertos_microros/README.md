# FreeRTOS on swc1

swc1 (RV32I, M モードのみ) 用の FreeRTOS ポートです。FreeRTOS-Kernel は無改造で使います。

## 準備

    tools/fetch_deps.sh          # FreeRTOS-Kernel、lwIP、Micro-CDR、Micro-XRCE-DDS-Client を third_party/ に取得
    uros/build_lib.sh            # APP=uros / bme を使う場合: uros/lib/libmicroros.a を作る (Docker 使用)

版は `fetch_deps.sh` の中でコミット番号で固定しています。`third_party/` にないものは、隣のディレクトリ
(`../FreeRTOS-Kernel` など。Makefile の `dep` の行) を探します。`KERNEL=` `LWIP=` `UXR=` `UCDR=` `SWC1=` でも指定できます。
`make sim` はこのリポジトリの RTL (1 つ上のディレクトリ) を使います。
`third_party/`、`uros/lib/`、`build*/` は git の管理外です。

ツールチェーンは `/opt/riscv32i` (rv32i、newlib)、シミュレーションには Verilator が必要です。

## ビルド

    make                  # build/freertos_swc1.elf / .2.hex (UART モニタの w 用)
    make sim              # swc1 の RTL を Verilator で動かしてセルフテスト
    make TICK_HZ=50       # ティック周波数 (既定 100 Hz)
    make FAST=0           # トラップ処理をスクラッチ RAM に置かない

`make` を実行する前に `CROSS` を確認してください。rv32im 用ツールチェーンの libgcc は mul/div を含み、
swc1 では不正命令になります (混入するとビルドがエラーになります)。

## 実機での実行

CS0 = PSRAM (init_qspicmd = 0)、50 MHz、115200 bps が前提です。UART モニタで `w 0` の後に
`build/freertos_swc1.2.hex` を送り、Ctrl-c、`g 0` で起動します。1 秒ごとに状態が1行表示され、
`OK err=0` なら正常です。クロックが違う場合は `DEFS=-DconfigCPU_CLOCK_HZ=...UL` を指定します。

起動時の `RTL ecall/interrupt check` が NG なら、ecall と割り込みの同時発生が未修正のビットです。
FATAL 時は直前 16 回のタスク切り替えと現在の TCB を表示します。

端末でキーを打つと `rx=` が増えます (UART 受信割り込み)。`pin=` は `interrupt_0` の立ち上がりで増えますが、
ピンは制約ファイルで異なります: `..._v2_nomal.xdc` は BTN0 (D9)、`..._v2_bmedemo.xdc` / `_eth` は Pmod JB 7 番 (J17)。
実行中に BTN3 (init_cpu_start) を押すと PC が 0 番地に戻ります。

実機確認 (Arty A7、2026-12-27): 20 分連続動作、UART 受信割り込み。ピン割り込みは実機未確認。

## UDP エコー (lwIP + ENC424J600)

    make APP=udp          # build_udp/freertos_swc1_udp.2.hex
    make APP=udp sim      # RTL + ENC424J600 モデルで ARP / ping / UDP を試験
    python3 tools/udp_test.py   # PC 側: 欠落、データ照合、往復時間

lwIP は無改造で使います。ドライバは `drivers/net` にあります (udp_loop_demo 由来。`drivers/README.md` 参照)。
PmodNIC100 は Pmod JB (`..._v2_bmedemo.xdc` / `_eth`: CS=E15、MOSI=E16、MISO=D15、SCK=C15)。
CS は SPI ブロックの CSVL レジスタで動かすので、これを持つ RTL が必要です。
D15 は起動時の init_qspicmd と兼用です。IP は 192.168.0.221/24 固定、UDP 7777 番、ping にも応答します。

- lwIP は `net` タスク 1 つの中だけで動きます (NO_SYS=1)。他のタスクから lwIP の関数を呼ばないでください。
- 受信は 1 ティック (10 ms) ごとのポーリングです。受信が途切れない間も、`net` は約 50 ms 動くごとに
  1 ティック以上 CPU を空けます (`NET_BUDGET`)。その間に下位タスクが使えるのは CPU の 1〜2 割程度なので、
  期限のあるタスクは `net` (優先度 3) より上に置いてください。
- 5 秒ごとの状態行: `tx=成功/失敗 echo=成功/失敗 maxpoll_us=受信処理の最大時間 stk=net の残りスタック(語) reg=レジスタ検査`。
- 起動時の `PSRAM byte write check` は、udp_loop_demo に記録のあるページ境界 (0x3fd) のバイト書き込み化けの検査です。

RTL シミュレーションでの往復時間 (ポーリング待ちを含む):

| UDP データ長 | FAST=1 | FAST=0 |
|---|---|---|
| 16 | 22 ms | 33 ms |
| 512 | 65 ms | 144 ms |
| 1472 | 約 150 ms | 約 375 ms |

メモリ: コード+定数 39 KB (うち 5.4 KB はスクラッチ RAM で実行)、RAM 約 107 KB
(FreeRTOS ヒープ 64 KB うち空き 51 KB、lwIP ヒープ 16 KB、起動時検査用 9 KB を含む)。

実機確認 (Arty A7、2026-12-27): 8〜1472 バイト各 30 回で欠落・化けなし。連続送信中も状態行は約 6 秒おきに出る。
平均往復時間 (ms)。「修正前」は受信が続く間 CPU を空けなかった版:

| UDP データ長 | 8 | 64 | 256 | 512 | 1024 | 1472 |
|---|---|---|---|---|---|---|
| 現在 | 22.3 | 29.0 | 50.9 | 88.8 | 134.6 | 179.7 |
| 修正前 | 17.5 | 20.9 | 40.2 | 66.3 | 117.4 | 163.1 |

## Micro XRCE-DDS Client (micro-ROS の通信層)

    make APP=xrce AGENT_IP=192.168.0.2      # build_xrce/freertos_swc1_xrce.2.hex (既定も 192.168.0.2)
    make APP=xrce sim AGENT_PORT=8888       # RTL を、この PC で動く本物の Agent につないで試験

Micro-XRCE-DDS-Client (3.0.2) と Micro-CDR (2.0.2) を無改造で使います。トピックは ROS 2 からそのまま見えます。

| トピック (std_msgs/msg/Int32) | 向き | 内容 |
|---|---|---|
| /swc1_count | ボード → ROS 2 | `PUB_MS` (既定 100 ms) ごとのカウンタ |
| /swc1_cmd | ROS 2 → ボード | 受け取った値を /swc1_reply に返す |
| /swc1_reply | ボード → ROS 2 | |

### PC 側の使い方 (コマンド 1 つ)

Windows のコマンドプロンプトで、このディレクトリから実行します (WSL の中では `python3 tools/demo.py`)。
Docker、Agent、中継を自動で起動し、Ctrl-C で終わると Agent も止めます。必要なのは Windows の Python と WSL の Docker だけです。

    python tools\demo.py                   # 温度グラフをブラウザに表示 (APP=bme)
    python tools\demo.py test              # /swc1_count、/swc1_cmd、/swc1_reply の試験 (APP=uros / xrce)
    python tools\demo.py agent             # Agent だけ

動かしたまま、別の窓で ROS 2 のコマンドを使えます。

    python tools\demo.py ros2 topic list
    python tools\demo.py ros2 topic echo /swc1/temperature
    python tools\demo.py shell             # ROS 2 の使えるシェル

- `board connected to the agent` と出れば接続成功です。20 秒たっても接続がなければ `no board yet` と出ます。
- UART に `ip ...` の後 `link up` が出ないときは、LAN ケーブルがつながっていません。挿せば自動でつながります。
- 初回だけイメージの取得 (約 500 MB) に時間がかかります。Windows では UDP 8888 の受信を許可してください。
- 窓を閉じて終わらせると Agent が残ります。`demo.py stop` で止めます。
- 変えられる値: `--port` (Agent)、`--web` (グラフ)、`--domain`、`--distro` (Docker のある WSL)、`--no-browser`。モードの前に書きます。

### PC 側を手動で動かす場合 (Docker)

`demo.py` が行うことを 1 つずつ実行する手順です。

Agent と ROS 2 (Jazzy) は Docker の公式イメージで動かします。WSL の Ubuntu 20.04 には Jazzy のパッケージがないためです。
この節の手順は `APP=xrce` と `APP=uros` (micro-ROS) で共通です。
ファームのビルドに Docker を使うのは、micro-ROS のライブラリを作り直すとき (`uros/build_lib.sh`) だけです。

1. Agent を起動 (WSL)。初回だけイメージを取得します。`docker ps` がエラーになるときは `sudo service docker start`。

       docker run -d --rm --name swc1_agent --net=host microros/micro-ros-agent:jazzy udp4 --port 8888 -v4

2. WSL2 が NAT 構成のときは、ボードから WSL へ届くように Windows のコマンドプロンプトで中継を動かします
   (UDP 8888 の受信を許可)。アドレスは WSL で `hostname -I` の先頭の値で、WSL の再起動で変わることがあります。

       python tools\udp_relay.py 172.29.25.221

3. ボードを起動します。UART に `connected` と出れば接続成功です。

4. ROS 2 側で確認 (WSL、このディレクトリで)。

       docker cp tools/ros_test.py swc1_agent:/tmp/
       docker exec -it swc1_agent bash -c "source /opt/ros/jazzy/setup.bash; python3 /tmp/ros_test.py"

   `ros2` コマンドを自由に使うときはコンテナに入ります。

       docker exec -it swc1_agent bash
       source /opt/ros/jazzy/setup.bash
       ros2 topic list
       ros2 topic echo /swc1_count
       ros2 topic pub --once /swc1_cmd std_msgs/msg/Int32 "{data: 123}"

5. 終了

       docker stop swc1_agent          # --rm 付きなのでコンテナも消える。イメージは残る

| 目的・症状 | 操作 |
|---|---|
| Agent のログ | `docker logs -f swc1_agent` (`session established` が出れば接続済み) |
| `name "/swc1_agent" is already in use` | 起動済み。`docker stop swc1_agent` してから起動 |
| `connecting to the agent` の繰り返し | 中継の画面に `client 192.168.0.221` が出るか確認。出なければファイアウォールか LAN、出るのに接続しなければ WSL のアドレスか Agent |
| 接続済みだが `ros2 topic list` に出ない | `ROS_DOMAIN_ID` がファームの `ROS_DOMAIN` (既定 0) と同じか確認 |
| イメージの削除 | `docker rmi microros/micro-ros-agent:jazzy` |

`DEFS=` で変えられる値: `-DPUB_MS=`、`-DPUB_BEST_EFFORT=1` (応答確認なしで送る)、`-DROS_DOMAIN=`、`-DLOST_MS=` (Agent 無応答とみなす時間)。

XRCE と lwIP は `xrce` タスク 1 つの中だけで動きます。他のタスクから `uxr_*` や lwIP の関数を呼ばず、キューで渡してください。
状態行: `conn=接続回数 pub/cmd=送信/受信数 late=周期遅れ full=履歴が満杯で送れなかった回数 drop=受信キューあふれ stk=残りスタック(語)`。

### スクラッチ RAM (12 KB) の割り当て (XRCE)

`sim/place.py` が FAST=0 のプロファイルから「1 バイトあたりのクロック数」の大きい順に選び、`port/fast1_xrce.ld` (コード) と
`port/fast1_xrce_bss.ld` (変数) を作ります。`xrce` タスクのスタック (2304 バイト) も置いています。作り直すとき:

    make APP=xrce sim FAST=0 AGENT_PORT=8888 XRCE_CLK=230000000 EXTRA="-DPUB_MS=10 -DNO_REG" BUILD=/tmp/p
    python3 sim/place.py /tmp/p/fwxrce_f0/prof /tmp/p/fwxrce_f0/freertos_swc1_xrce.map 2304 port/fast1_xrce.ld

RTL シミュレーションでの、10 ms 周期で送らせたときの実際の送信数 (/swc1_reply を含む):

| 構成 | 1 秒あたり |
|---|---|
| スクラッチ RAM 不使用 (FAST=0) | 約 8 |
| 最初の FAST=1 (コードだけ) | 約 12 |
| 現在 | 約 46 |
| 現在、PUB_BEST_EFFORT=1 | 約 77 |

/swc1_cmd を受けてから /swc1_reply を出すまで平均 39 ms (PUB_MS=100、シミュレーション)。

実機確認 (Arty A7、2026-12-27、PUB_MS=100、ros_test.py): /swc1_count 214 件で欠番なし (10.1 件/秒)、
/swc1_cmd → /swc1_reply 200 件で漏れなし、ROS 2 から見た往復は最小 20.6 / 平均 27.5 / 最大 50.6 ms。
上の送信数の上限 (約 46 件/秒) は実機では未測定。

## micro-ROS (ROS 2 Jazzy、rcl / rclc)

    uros/build_lib.sh                      # uros/lib/libmicroros.a を作る (Docker 使用。作成済みなら不要)
    make APP=uros AGENT_IP=192.168.0.2     # build_uros/freertos_swc1_uros.2.hex (既定も 192.168.0.2)
    make APP=uros sim AGENT_PORT=8888      # RTL を、この PC で動く本物の Agent につないで試験

ノード `/swc1`、タイマ、パブリッシャ 2 個、サブスクライバ、executor を rclc で書いた例です (`uros/uros_main.c`)。
トピックは XRCE 版と同じなので、PC 側は「PC 側の使い方」のとおりです (`python tools\demo.py test`)。
`ros2 node list` に `/swc1` が出るのが XRCE 版との違いです。

- rcl / rclc の関数は `uros` タスクの中だけで呼んでください。他のタスクとはキューで受け渡します。
- `uros/uros_port.c` がメモリ (FreeRTOS ヒープ)、時刻 (起動からの時間)、アトミック操作、通信路を micro-ROS に渡します。
- 数の上限 (ノード 1、publisher 8、subscription 8、service / client 各 2) は `uros/colcon.meta` で決まります。
  変えたら `uros/build_lib.sh` をやり直します。初回はソースの取得にネットワークが必要で、以後は volume `swc1_uros_ws` に残ります。
- Agent が止まると自動で接続し直します。
- `DEFS=` で変えられる値: `-DPUB_MS=`、`-DPUB_BEST_EFFORT=1`、`-DPING_MS=` (best effort 時の Agent 確認の間隔)、
  `-DMAX_FAILS=`、`-DROS_DOMAIN=`、`-DUROS_STACK=` (語)。
- 状態行: `conn=接続回数 pub/cmd=送信/受信数 fail=送信失敗 drop=受信キューあふれ stk=残りスタック(語) heap=空きヒープ`。

メモリ: 約 272 KB (うち FreeRTOS ヒープ 64 KB、空き約 60 KB)。スクラッチ RAM は `port/fast1_uros.ld` と `fast1_uros_bss.ld` で、
`uros` タスクのスタック (3072 バイト) も置いています。作り直し方は XRCE 版と同じです (`APP=uros`、`fwuros_f0`、`3072`)。

性能 (RTL シミュレーション、/swc1_reply を含む送信数の上限は 10 ms 周期で送らせて測定):

| | micro-ROS | XRCE 直接 |
|---|---|---|
| 上限 FAST=1 | 約 28 件/秒 | 約 46 件/秒 |
| 上限 FAST=1、PUB_BEST_EFFORT=1 | 約 36 件/秒 | 約 77 件/秒 |
| 上限 FAST=0 | 約 10 件/秒 | 約 8 件/秒 |
| /swc1_cmd → /swc1_reply 平均 (PUB_MS=100) | 68 ms | 39 ms |

上限は 0.5〜2.5 秒分の測定からの概算です (FAST=0 は特に測定数が少ない)。

実機確認 (Arty A7、2026-12-27、PUB_MS=100、ros_test.py): /swc1_count 28 件で欠番なし (10.4 件/秒)、
/swc1_cmd → /swc1_reply 20 件で漏れなし、ROS 2 から見た往復は最小 32.9 / 平均 55.7 / 最大 146.8 ms。
約 30 秒の間、送信失敗・再接続・受信あふれなし、空きヒープ一定。送信数の上限、長時間動作、Agent 再起動後の再接続は実機では未確認。

## 温度計デモ (BME280 → micro-ROS → ブラウザのグラフ)

    make APP=bme AGENT_IP=192.168.0.2             # flash 版: build_bme_flash/freertos_swc1_bme_flash.hex
    make APP=bme MEM=ram AGENT_IP=192.168.0.2     # 従来の PSRAM 版: build_bme/freertos_swc1_bme.2.hex (モニタの w 0 用)
    make APP=bme sim AGENT_PORT=8888 XRCE_CLK=300000000   # RTL + BME280 モデル (ホスト側は本物の Agent)

実機と同じ Agent やドメインでシミュレーションするとトピックが混ざります。別ポートの Agent と `EXTRA=-DROS_DOMAIN=77` を使ってください。

### flash への書き込みと起動

`../flashwr` を使います (pyserial が必要、COM 番号は環境に合わせる。モニタの端末は閉じておく)。
flash の 0 番地から約 160 KB を消去して書くので、今入っているプログラムは消えます。

    cd ..\flashwr
    python flashwr_send.py COM3 ..\freertos_microros\build_bme_flash\freertos_swc1_bme_flash.hex --load flashwr.hex

`done` と出たら、UART モニタで Ctrl-c、`g 0` で起動します。書き込みは初回と変更時だけです。
`.2.hex` は PSRAM 用なので使いません。

| アドレス | デバイス | 内容 (`port/link_flash.ld`) |
|---|---|---|
| 0x00000000 | CS0 flash | コード、定数、`.data` とスクラッチ用コードの初期イメージ (約 160 KB) |
| 0x01000000 | CS1 PSRAM (8 MB として配置) | `.data`、`.bss`、FreeRTOS ヒープ、割り込みスタック (約 122 KB) |
| 0x03000000 | スクラッチ RAM 12 KB | 速くしたいコードと変数、`uros` タスクのスタック (PSRAM 版と同じ) |

`.data` とスクラッチ用コードは起動時に `start.S` がコピーします。他のアプリも `MEM=flash` でビルドできます (ビルドのみ確認)。
flash 版は RTL シミュレーションと実機で確認済みです。

`/swc1/temperature` (sensor_msgs/msg/Temperature、℃) を 1 秒ごとに送ります。I2C と BME280 のドライバは
`drivers/sensor` にあります (udp_sensor_demo のものを無改造で使用)。

| BME280 | swc1 | Arty A7 (`..._v2_bmedemo.xdc`) |
|---|---|---|
| SCL | GPIO[1] | Pmod JA 2 番 (B11) |
| SDA | GPIO[2] | Pmod JA 3 番 (A11) |
| VCC / GND | | Pmod JA 6 番 (3.3 V) / 5 番 |

アドレスは 0x76 です。FPGA 側のプルアップはないので、センサ基板のプルアップが必要です。
`..._v2_eth.xdc` のビットでは GPIO の出るピンが違います。

グラフの表示は `python tools\demo.py` だけです (「PC 側の使い方」を参照。ホストへの ROS 2 のインストールは不要)。
手動の場合は、Agent と中継を起動してから:

    docker cp tools/temp_graph.py swc1_agent:/tmp/
    docker cp tools/temp_graph.html swc1_agent:/tmp/
    docker exec -it swc1_agent bash -c "source /opt/ros/jazzy/setup.bash; python3 /tmp/temp_graph.py"

Windows のブラウザで http://localhost:8000/ を開きます。Ctrl-C で終了。`--csv ファイル` で記録、`--port` でポート変更。

- 読み出し 1 回に 0.2〜0.3 秒かかるので、`sensor` タスク (優先度 2) で読み、長さ 1 のキューで `uros` タスク (優先度 3) に渡します。
- センサが応答しないときは UART に `no BME280 at 0x76` と出し、1 秒ごとに初期化からやり直します。
- 状態行: `temp=最新値 read=成功/失敗 conn=接続回数 pub/fail=送信成功/失敗 stk=uros/sensor の残りスタック(語)`。
- `DEFS=` で変えられる値: `-DPERIOD_MS=`、`-DI2C_DELAY_US=` (SCL 半周期、既定 1000)、`-DROS_DOMAIN=`。
- メッセージの `stamp` は Agent の PC の時計に合わせた値です。WSL の時計が飛ぶとずれるので、グラフは使っていません。

実機確認 (Arty A7): PSRAM 版 (2026-12-27) は動作を確認。flash 版 (2026-12-28、`demo.py` 使用) は 63 件を 1.0 秒間隔で欠けなく受信。
どちらも長時間動作は未確認。

### ホストに ROS 2 を直接入れる場合 (任意)

`rviz2` や `rqt_plot` を使いたいときだけ必要です。Jazzy は Ubuntu 24.04 用なので、WSL では Ubuntu-24.04 に入れます
(手順は https://docs.ros.org/en/jazzy/Installation/Ubuntu-Install-Debs.html より。この PC では未実施)。

    wsl -d Ubuntu-24.04                       # Windows のコマンドプロンプトで。なければ wsl --install -d Ubuntu-24.04
    sudo apt update && sudo apt install -y locales software-properties-common curl
    sudo locale-gen en_US en_US.UTF-8 && sudo update-locale LC_ALL=en_US.UTF-8 LANG=en_US.UTF-8
    export LANG=en_US.UTF-8
    sudo add-apt-repository universe
    V=$(curl -fsSL -o /dev/null -w '%{url_effective}' https://github.com/ros-infrastructure/ros-apt-source/releases/latest | awk -F/ '{print $NF}')
    curl -L -o /tmp/ros2-apt-source.deb "https://github.com/ros-infrastructure/ros-apt-source/releases/download/${V}/ros2-apt-source_${V}.noble_all.deb"
    sudo dpkg -i /tmp/ros2-apt-source.deb
    sudo apt update && sudo apt upgrade
    sudo apt install ros-jazzy-desktop

使うとき (Agent は Docker のまま):

    source /opt/ros/jazzy/setup.bash
    export FASTDDS_BUILTIN_TRANSPORTS=UDPv4   # ないとトピックは見えてもデータが届かない (コンテナと共有メモリを使えないため)
    python3 tools/temp_graph.py               # または ros2 run rqt_plot rqt_plot /swc1/temperature/temperature

## 構成

| ファイル | 内容 |
|---|---|
| port/port_swc1.c | FRC によるティック、割り込みの振り分け |
| port/swc1.h | I/O レジスタ定義 |
| port/start.S | 起動処理 |
| port/link_ram.ld, link_flash.ld | メモリ配置: CS0 PSRAM 1MB だけ (`MEM=ram`) / CS0 flash + CS1 PSRAM (`MEM=flash`) |
| port/sections.ld | 両方に共通のセクション配置 |
| drivers/ | ENC424J600 / SPI、I2C / BME280 のドライバ |
| demo/ | FreeRTOSConfig.h、セルフテスト、共通の診断 (diag.c) |
| udp/ | UDP エコー、lwipopts.h |
| xrce/ | XRCE クライアント、lwIP の netif とトランスポート |
| uros/ | micro-ROS の例、移植層、ライブラリの作成 (Docker) |
| bme/ | 温度計デモ (BME280) |
| port/arith.c, muldi3.S | 速い乗除算 (libgcc の置き換え) |
| tools/ | 依存ソースの取得 (fetch_deps.sh)、PC 側の一括起動 (demo.py)、試験 (udp_test.py、ros_test.py)、温度のグラフ (temp_graph.py / .html)、WSL 用の中継 (udp_relay.py) |
| sim/ | RTL テストベンチ |

外部割り込みは `lSwc1ExternalInterruptHandler(status)` を定義して受けます。割り込み要因はクリア済みで
渡されます。コンテキストスイッチが必要なら 0 以外を返してください。

## 注意

- 標準の MTIME 用コードは使えません。FRC の割り込みは比較値を進めても消えず、0xC000F810 の bit2 に
  0 を書く必要があります。
- QSPI からの実行は 1 命令 約130 クロックです。RTL シミュレーションでのトラップ1回の平均は、
  FAST=1 で ecall 約1.4万 / ティック 約2万クロック、FAST=0 で 約3.1万 / 約4.5万クロック。
  セルフテストの負荷では 200 Hz は処理しきれません。
- ecall と割り込みの同時発生が修正された RTL (swc1 39085ba 以降) が対象です。MIE=0 の ecall を無視する
  古い RTL では、クリティカルセクション内の portYIELD() が失われます。
- init_cpu_start は起動後に 0 へ戻す必要があります (1 の間は PC が開始番地に戻り続けます)。
