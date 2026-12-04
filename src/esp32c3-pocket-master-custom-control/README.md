# ESP32-C3 Pocket Master 自定义控制端固件

跑在合宙 AirM2M ESP32-C3 核心板上的 BLE-MIDI 客户端：主动配对 `Pocket Master BLE`，把 8 个按键映射为可配置的 MIDI CC，通过 USB 串口接收行式 JSON 配置。本 README 说明如何在 Arduino IDE 里从零搭建环境、编译烧录，以及烧录后怎么确认它在正常工作。

- 上位机在线地址：[https://myst729.github.io/pocket-master-custom-control/](https://myst729.github.io/pocket-master-custom-control/)

## 目录

- [1. 硬件与板型](#1-硬件与板型)
  - [引脚定义（都在 `.ino` 顶部，按实际硬件改宏即可）](#引脚定义都在-ino-顶部按实际硬件改宏即可)
- [2. 开发环境依赖](#2-开发环境依赖)
  - [2.1 开发板支持包](#21-开发板支持包)
  - [2.2 库（`工具 → 管理库`）](#22-库工具--管理库)
- [3. 开发板设置（Arduino IDE 的"工具"菜单）](#3-开发板设置arduino-ide-的工具菜单)
- [4. 编译与烧录](#4-编译与烧录)
- [5. 串口配置协议（手动调试用）](#5-串口配置协议手动调试用)
- [6. 配对与运行状态](#6-配对与运行状态)
- [7. 常见问题](#7-常见问题)
- [8. 目录结构](#8-目录结构)

---

## 1. 硬件与板型

| 项目         | 说明                                                             |
| ------------ | ---------------------------------------------------------------- |
| 开发板       | 合宙 AirM2M ESP32-C3 核心板（4 MB Flash，ESP32-C3 RISC-V）       |
| Arduino 板型 | `AirM2M Core ESP32C3`，FQBN 为 `esp32:esp32:AirM2M_CORE_ESP32C3` |
| USB 转串口   | 板载 CH343P，接 ESP32-C3 的 UART0（GPIO20/21）                   |
| 串口波特率   | 115200                                                           |
| 供电 / 电池  | 18650 + MCP73831 充电管理；电池电压经 820K/820K 分压进 ADC       |

> 这块板的 GPIO18/19（ESP32-C3 原生 USB 引脚）在板上是悬空的，USB 走的是 CH343P。因此 **"USB CDC On Boot" 必须保持 Disabled**，开了也没用。
>
> Windows 下如果设备管理器里看不到 COM 口，先安装沁恒（WCH）CH343/CH340 系列 USB 转串口驱动。

### 引脚定义（都在 `.ino` 顶部，按实际硬件改宏即可）

| 功能                             | GPIO             | 备注                                         |
| -------------------------------- | ---------------- | -------------------------------------------- |
| KEY1 / KEY2 / KEY3 / KEY4        | 7 / 6 / 8 / 13   | 按下为低电平，内部上拉                       |
| KEY5 / KEY6 / KEY7 / KEY8        | 10 / 3 / 19 / 18 | 同上                                         |
| ERASE                            | 5                | 长按 3 秒清除已学习的 BLE 对端地址           |
| 电池分压 ADC                     | 2                | 分压比由 `BATTERY_ADC_RESISTOR_V/G` 配置     |
| 充电检测（MCP73831 STAT）        | 4                | 低电平表示正在充电                           |
| 低电量 LED / 充电 LED / 配对 LED | 0 / 1 / 12       | 高电平点亮；正常状态时熄灭，需要关注时才闪烁 |

如果你的按键、LED 或分压电阻和上面不一致，直接改 `esp32c3-pocket-master-custom-control.ino` 顶部的宏后重新编译烧录，其他模块不用动。

---

## 2. 开发环境依赖

### 2.1 开发板支持包

1. Arduino IDE 2.x（本机验证版本对应的 IDE 自带 arduino-cli 即可）。
2. `文件 → 首选项 → 附加开发板管理器网址`，加入：

   ```
   https://espressif.github.io/arduino-esp32/package_esp32_index.json
   ```

3. `工具 → 开发板 → 开发板管理器`，搜索 `esp32`，安装 **esp32 by Espressif Systems**。本工程验证过的版本是 **4.0.0**（更老版本可能没有这块板型，更新版本未逐一验证）。

### 2.2 库（`工具 → 管理库`）

| 库名（库管理器里的名字）               | 验证版本 | 用途                                |
| -------------------------------------- | -------- | ----------------------------------- |
| BLE-MIDI（作者 lathoub）               | 2.2      | BLE-MIDI 传输层模板与 `MIDI.h` 对接 |
| NimBLE-Arduino（作者 h2zero）          | 2.6.0    | BLE 协议栈                          |
| Arduino_JSON（作者 Arduino）           | 0.2.2    | 串口配置协议的 JSON 解析 / 生成     |
| MIDI Library（作者 FortySevenEffects） | 5.0.2    | BLE-MIDI 的依赖                     |

库管理器可能会把 `ArduinoBLE` 等也作为 BLE-MIDI 的依赖提示安装，照做即可；本工程实际走的是 NimBLE 分支。

注意两个容易踩的坑：

- **是 `Arduino_JSON`，不是 `ArduinoJson`**（bblanchon 那个）。包名写错会导致 `#include <Arduino_JSON.h>` 找不到。
- **不要删除或改写项目目录里的 `ble_midi_client.h`**。BLE-MIDI 2.2 自带的 ESP32 客户端头是按 NimBLE 1.x API 写的，和 NimBLE 2.x 不兼容；这个本地副本已适配 2.6.0，并由 `.ino` 直接引用，不修改已安装的库文件。如果以后升级 NimBLE 大版本，可能需要按同样方式重新适配这个副本。

扫描过程日志默认关闭（避免刷屏）。排障时**不用重刷固件**：打开上位机日志区、点"清空"左侧的"详细日志"按钮即可切换；也可以手动发 `{"cmd":"verbose","on":true}`。这个开关只控制 BLE 扫描高频日志，配对成功 / 失败等关键事件始终输出。如需改开机默认值，仍可在编译期定义 `BLEMIDI_SCAN_DEBUG=1`（运行时仍可再关掉）。

---

## 3. 开发板设置（Arduino IDE 的"工具"菜单）

| 菜单项                               | 选择                        | 说明                             |
| ------------------------------------ | --------------------------- | -------------------------------- |
| 开发板                               | esp32 → AirM2M Core ESP32C3 | 找不到就检查支持包版本和附加网址 |
| Upload Speed                         | 921600                      | 上传不稳定时降到 115200          |
| USB CDC On Boot                      | **Disabled**                | 必须；本板 USB 是 CH343P 转 UART |
| CPU Frequency                        | 160 MHz (WiFi)              | 默认                             |
| Flash Frequency                      | 80 MHz                      | 默认                             |
| Partition Scheme                     | Default 4MB with spiffs     | 默认，固件远小于 1.2 MB APP 分区 |
| Core Debug Level                     | None                        | 排障时可临时改                   |
| Erase All Flash Before Sketch Upload | Disabled                    | 不要随便开，会清掉 NVS 配置      |
| Port                                 | CH343P 对应的 COM 口        | 装好驱动后才会出现               |

也可以用命令行编译验证（把路径换成你本机实际位置）：

```bash
"C:/Program Files/Arduino IDE/resources/app/lib/backend/resources/arduino-cli.exe" \
  compile --fqbn esp32:esp32:AirM2M_CORE_ESP32C3 \
  "C:/Users/deng/Documents/Arduino/esp32c3-pocket-master-custom-control"
```

---

## 4. 编译与烧录

1. 把整个文件夹放到 Arduino 的 sketches 目录（默认 `文档/Arduino/`）。**文件夹名要和 `.ino` 文件名保持一致**，Arduino IDE 对此有硬性要求；改名时两者一起改。
2. 按第 2、3 节装好支持包和库，选好板型与端口。
3. 打开 `esp32c3-pocket-master-custom-control.ino`，点"验证"编译，再点"上传"。
4. 合宙板一般能自动进入下载模式；如果一直卡在 `Connecting...`，按住板上 BOOT 键，等日志出现连接信息后松开。
5. 打开串口监视器，波特率设 **115200**。正常启动会看到类似：

   ```
   [蓝牙] 按名称搜索 Pocket Master BLE
   ```

   如果之前连过，会显示：

   ```
   [蓝牙] 按已学习地址回配 aa:bb:cc:dd:ee:ff
   ```

   配对/断开时也会输出相应事件。扫描细节默认不打印，按第 2 节打开 `BLEMIDI_SCAN_DEBUG` 可看到广播设备。

---

## 5. 串口配置协议（手动调试用）

USB 串口为 115200 8N1，每行一个 JSON，以 `\n` 结束。配置通常由配套上位机（Web / Electron 版）自动完成，手动调试可直接在串口监视器里发：

| 命令                                                  | 作用                                                                                                              |
| ----------------------------------------------------- | ----------------------------------------------------------------------------------------------------------------- |
| `{"cmd":"ping"}`                                      | 探测设备，应答含 `product` / `version`                                                                            |
| `{"cmd":"get"}`                                       | 读取 8 个按键的当前配置                                                                                           |
| `{"cmd":"set","key":1,"cc":24,"value":0,"channel":1}` | 改单个按键：`key` 1..8，`cc` 0..127 / 255=禁用，`value` 0..127 / 255=切换 / 254=循环（仅 cc=94），`channel` 1..16 |
| `{"cmd":"reset"}`                                     | 恢复默认按键表（写 NVS）                                                                                          |
| `{"cmd":"reload"}`                                    | 重新从 NVS 载入按键表到运行时，立即生效；不重启、串口不断连                                                       |
| `{"cmd":"verbose","on":true}`                         | 打开/关闭 BLE 扫描详细日志，`false` 关闭；立即生效，不重启、不写 NVS                                              |
| `{"cmd":"emulate","on":true}`                         | 打开/关闭按键模拟；省略 `on` 则取反切换。未配对时打按键日志并推进状态；不重启、不写 NVS                           |
| `{"cmd":"power"}`                                     | 调试：即时采样电池电压（mV）与电量百分比；只读，不写 NVS、不改运行时状态                                          |
| `{"cmd":"forget"}`                                    | 忘记已学习 BLE 地址并立即重启（不动按键配置）                                                                     |
| `{"cmd":"factory"}`                                   | 恢复出厂：清除学习地址 + 默认按键表，重启后生效                                                                   |
| `{"cmd":"reboot"}`                                    | 纯重启，保留用于需要完整重启的场景（不清 NVS）                                                                    |

应答形如 `{"ok":true,"cmd":"ping","product":"pocket-master-custom-control","version":"v0.2.1","verbose":false,"emulate":false}`；`verbose` / `emulate` 反映当前两个运行时开关的状态。`set` 越界等错误会返回 `{"ok":false,"cmd":"set","error":"out of range"}`。

`power` 应答形如 `{"ok":true,"cmd":"power","milliVolts":4000,"percent":80}`：`milliVolts` 是即时采样的电池电压（单位 mV），`percent` 是按 18650 电压曲线换算的电量百分比（0～100，仅供参考）。它只用于调试，上位机 UI 没有按钮，可通过串口监视器或 DevTools 的 `window.__pocketDebug.send("power")` 调用。

两个注意点：

- BLE-MIDI 库自己的调试文本也打在同一个串口上。解析时只认以 `{` 开头且含 `ok` 字段的行。
- 上位机必须用 `product == "pocket-master-custom-control"` 校验设备身份，避免误连到别的 ESP32 工程。
- `set` / `reset` 只写 NVS，运行时表要等 `reload` 才更新；上位机保存/恢复默认后会自动发 `reload`，无需重启和重新建连。`reboot` 命令仍保留，供需要完整重启的场景使用。

默认按键表（CC / 值 / 通道）：

| 按键 | CC  | 值  | 功能          |
| ---- | --- | --- | ------------- |
| KEY1 | 24  | 0   | Preset -      |
| KEY2 | 25  | 0   | Preset +      |
| KEY3 | 58  | 0   | Tuner GUI Off |
| KEY4 | 58  | 127 | Tuner GUI On  |
| KEY5 | 92  | 0   | Drum GUI Off  |
| KEY6 | 92  | 127 | Drum GUI On   |
| KEY7 | 93  | 0   | Drum Stop     |
| KEY8 | 93  | 127 | Drum Play     |

CC 22/23/24/25 支持长按连发（500 ms 后开始，每 200 ms 一次）；时间参数在 `.ino` 顶部改。

`value=254` 是「循环」型（仅 cc=94 鼓机节奏型有意义）：按键每触发一次依次发 `0`（1/4）→ `1`（2/4）→ … → `9`（9/8）→ `0`，同样支持长按连发。当前循环位置只在运行时变量里，**不写 NVS**，开机或 `reload` 后从第一个节奏型重新开始；BLE 未配对导致发送失败时进度不推进。`get` 读到的仍是配置值 `254`。

`cc=255` 是「禁用」型：该键按下后**不发送任何 MIDI**，也不参与长按连发。`255` 超出合法 CC 范围 0..127，是带外标记；与 `value=255`（切换）属于不同字段、互不冲突。`get` 照常回读 `cc=255`，`reload` 后立即生效。上位机在「功能」下拉末尾选「禁用」时写入（同时写 `value=0`、`channel=1`）。按下时无论是否配对都会打印 `[按键] KEYn → 禁用，未发送`（上位机日志面板显示为青色），这是按键日志的唯一例外——配对时也不发 MIDI，但会打日志。

**未配对时的按键日志 / 模拟模式**：设备没和 Pocket Master 配对时，按键按下去本来不会发 MIDI。现在这种情况会在串口打印一行 `[按键] KEYn → CCx = v (CHc)`（上位机日志面板显示为青色），方便不接 PM 也能核对配置；禁用键打印 `[按键] KEYn → 禁用，未发送`。`emulate` 命令控制未配对时是否**推进状态**：

- 默认（关闭）：按键照常打日志，但“切换 / 循环”状态回滚，循环键每次都显示第一个值——反映真实未配对行为。
- 打开（`{"cmd":"emulate","on":true}`）：未配对也放行状态推进，连续按循环键能看到 `0 → 1 → 2 → …`，切换键照常翻转，便于验证序列。

已配对时普通键正常发给 PM、不打按键日志（禁用键除外，它配对时也打日志），`emulate` 不生效。该开关是运行时变量，不写 NVS，重启后复位为关闭。

---

## 6. 配对与运行状态

- **首次启动**：NVS 里没有对端地址，按固定名称 `Pocket Master BLE` 扫描配对。这个名字在 `.ino` 里写死，不要改。
- **之后启动**：配对成功后把对端 MAC 存进 NVS，下次按地址精确回配；30 秒配不上就清掉地址并重启，退回按名称搜索。
- **清除地址**：长按 ERASE 引脚（GPIO5）3 秒（同时重置按键配置），或在上位机点“清除配对信息”（发 `forget`，只清地址，按键配置不变）。需要连按键一起恢复默认时用 `factory`。
- **空闲睡眠**：电池供电、不在充电、且最近 6 秒没有串口数据时，30 分钟无按键操作进入浅睡眠；任意按键唤醒后重启（配置保留）。充电中或上位机正在配置时不会睡。

---

## 7. 常见问题

| 现象                                                         | 排查方向                                                                                                     |
| ------------------------------------------------------------ | ------------------------------------------------------------------------------------------------------------ |
| 板型菜单里没有 AirM2M Core ESP32C3                           | 检查附加开发板网址与 esp32 支持包版本（4.0.0 已验证）                                                        |
| 编译报 `NimBLEDevice has not been declared` 或回调签名不匹配 | 确认 NimBLE-Arduino 为 2.6.0 附近版本，且项目内的 `ble_midi_client.h` 没被删改                               |
| 编译报找不到 `Arduino_JSON.h`                                | 装的是 `Arduino_JSON`（Arduino），不是 `ArduinoJson`（bblanchon）                                            |
| 串口乱码 / 没有日志                                          | 波特率 115200；确认选的是 CH343P 的 COM 口，且 USB CDC On Boot 为 Disabled                                   |
| 搜不到 Pocket Master BLE                                     | 确认对端正在广播且名称完全一致；用上位机“详细日志”按钮打开扫描日志看广播；地址过期时发 `forget` 退回按名搜索 |
| 改完配置没生效                                               | `set`/`reset` 只写 NVS，需发 `reload`；上位机正常会自动发                                                    |
| 上传一直 `Connecting...`                                     | 按住 BOOT 再上传，出现连接信息后松开                                                                         |

---

## 8. 目录结构

```
esp32c3-pocket-master-custom-control/
├── README.md                                 # 本文件：协议说明、编译烧录、常见问题
├── esp32c3-pocket-master-custom-control.ino  # 引脚/常量/默认按键表 + setup/loop + BLE 胶水逻辑
├── ble_midi_client.h                         # BLE-MIDI 客户端本地副本（适配 NimBLE 2.x）
├── ble_app.h/.cpp                            # 配对状态、地址学习、回配超时、睡眠、按键模拟状态
├── ble_peer.h/.cpp                           # 对端地址 NVS 持久化 + 长按清除
├── config_serial.h/.cpp                      # 行式 JSON 配置协议
├── keys.h/.cpp                               # 按键映射 NVS 读写/reload、去抖、长按连发
├── led.h/.cpp                                # LED 闪烁控制（Ticker 统一相位，状态切换立即生效）
├── power.h/.cpp                              # 电量检测、充电状态、空闲睡眠
└── scan_log.h/.cpp                           # 扫描详细日志运行时开关
```

各模块通过 `.ino` 顶部的宏和 `begin()` 注入参数配置，改硬件时优先改 `.ino`，通常不需要动模块内部。
