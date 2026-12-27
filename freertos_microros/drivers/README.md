# ボードのドライバ

| ディレクトリ | 内容 | 元 |
|---|---|---|
| net/ | ENC424J600、SPI、時間待ち、lwIP の netif、printf | `risc-v-wg/udp_loop_demo` の `lwip_port/`、`ether_task/ether_printf.c` |
| sensor/ | GPIO による I2C、BME280 | `../udp_sensor_demo/sensor/` (7e04f82) |

`net/` は udp_loop_demo の 3a757f1 に、手元にあった未コミットの変更を加えたものです (実機確認はこの版で実施)。
主な違いは、CS を GPIO[0] でなく SPI ブロックの CSVL / CSMD レジスタで動かすこと、送受信カウンタ、
`swc1_delay_us()` の 32 ビット化です。元のリポジトリの 3a757f1 とは置き換えられません。

取り込み時の変更は、`enc424j600if.c` の include の場所だけです。
