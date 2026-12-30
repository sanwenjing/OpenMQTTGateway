# OpenMQTTGateway · ESP8266 433 MHz / 红外网关（个人分支）

> **这是个人修改分支，不是上游官方版本。**
> 上游项目：[1technophile/OpenMQTTGateway](https://github.com/1technophile/OpenMQTTGateway)
> 上游文档：[docs.openmqttgateway.com](https://docs.openmqttgateway.com)

本项目在 NodeMCU（ESP8266）上跑一个 433 MHz 收发 + 红外收发的 MQTT 网关，并补上了上游只给 ESP32 提供的 Web 配置后台。适合把老式 433 遥控开关、红外家电接进 Home Assistant 这类平台。

---

## 一、与上游的关系

- 本仓库 fork 自 [OpenMQTTGateway](https://github.com/1technophile/OpenMQTTGateway)，基线为上游 `development` 分支的 `68b4d60`。
- 上游及本分支均以 **GNU GPL v3** 发布，许可证全文见仓库根目录 [`LICENSE.txt`](./LICENSE.txt)。
- 原始代码的著作权归 **1technophile 及 OpenMQTTGateway 贡献者** 所有；本分支新增部分的著作权归本仓库维护者所有，同样以 GPL-3.0 授权。
- 本分支的修改**未经上游审核**，不代表上游立场。遇到问题请提到本仓库，不要去上游仓库开 issue。
- 上游的赞助、周边商品、社区运营等内容属于上游项目自身的推广，本分支不再转载。

## 二、本分支做了什么

### 1. ESP8266 Web 配置后台（新增）

上游的 `ZwebUI` 只在 ESP32 下编译，8266 用不了。本分支实现了轻量替代：

| 路径 | 作用 |
|---|---|
| `/` | 状态页：IP、MAC、SSID、RSSI、运行时长、剩余内存、RF 中断/解码计数 |
| `/config` | 配置页：MQTT 连接参数、主题前缀、网关名 |
| `/api/status` | 上述状态数据的 JSON 接口 |
| `/api/sys` | 完整系统状态 JSON（与 `SYStoMQTT` 相同内容），调试用 |
| `/api/config` | 配置的读取（GET）与写入（POST），写入后存 flash |
| `/help` | 接线与维修帮助：引脚、供电、恢复操作、烧录/OTA、错误码、故障排查、MQTT 主题 |
| `/api/help` | 与 MQTT `.../help` 相同的 JSON，由编译宏生成引脚 |
| `/rf/send?v=&p=&pl=&b=` | 网页直接发一个 433 码，调试用 |
| `/update` | 网页 OTA 升级 |

页面全部放在 PROGMEM，动态数据由浏览器 `fetch` 拉取，避免在 ESP 上拼接大字符串。Wi-Fi 与引脚配置**有意不开放**网页修改，防止改错失联。

### 2. 多 SSID 记忆（新增）

- 最多记忆 3 组 Wi-Fi，按优先级顺序重连。
- 断网后只重连，**不会自作主张开热点**。
- 复位按钮：开机瞬间按住 = 清配置；单击 = 只清 Wi-Fi（保留 MQTT）；双击 = 恢复出厂。
- 保留 6 小时看门狗。

### 3. 收发链路修复

- **修复接收被永久关闭**：原代码发送前 `disableReceive()`，而重新开启接收的语句被包在 CC1101 专用分支里，普通 rc-switch 板发过一次码后就再也收不到。已改为无条件恢复。
- **统一回执格式**：JSON 命令与纯字符串命令的回执都发成 `{"value":N}`，Home Assistant 一个 `value_template` 就能通吃两种格式。

### 4. MQTT 自描述与状态增强（v1.2.0 / v1.2.1）

- **`.../info`（retained）**：上线公告，含设备名、MAC、IP、固件版本、主题前缀、help 主题地址。
- **`.../help`（retained，schema 2）**：
  - `topics`：全部 MQTT 主题（含诊断用的 `RFtoMQTT`）、方向和发码示例；
  - `errors`：错误码及中文说明；
  - `build`：编译环境、板子、模块；
  - `hardware`：引脚定义（由 `RF_RECEIVER_GPIO` 等编译宏生成，不会与固件脱节）、供电注意、空闲引脚；
  - `maintenance`：Web/配置/OTA 地址、复位按钮操作、flash 与配置区说明；
  - `troubleshooting`：常见故障排查步骤。
- **`.../commands/help`**：发送任意内容，立即重新发布一次 `.../help`。
- **`.../commands/status`**：发送任意内容，立即上报一次 `.../SYStoMQTT`。
- **`.../error`**：命令无效时返回中文提示，`{"err":"bad_json"|"bad_value","topic":...,"hint":...}`。
- `SYStoMQTT` 新增 `heapmax`、`heapfrag`、`reset`、`mqttconn`、`rfIsr`、`rfDecoded` 等诊断字段。
- Web 新增 `/help` 页面（内容来自 `/api/help`，不依赖 MQTT broker），手机连上板子即可查接线和维修说明。

### 5. 凭据不再入库

broker 的地址、账号、密码不写在 `environments.ini`，也不进版本库。改为：

```
main/secrets.example.h   # 模板，进仓库
main/secrets.h           # 真实值，已被 .gitignore 忽略
```

`User_config.h` 通过 `__has_include("secrets.h")` 引入，优先级高于默认值。新克隆后先复制模板再填值即可编译。

---

## 三、硬件与接线

测试板：NodeMCU v1.0 / ESP8266EX / 4 MB Flash。

| 用途 | 引脚 | 备注 |
|---|---|---|
| 433 接收模块 DATA | D3 (GPIO0) | 建议用超外差模块（RXB6 / WL101-341） |
| 433 发射模块 DATA | RX (GPIO3) | 与串口 TX 共用，打日志时会有短促干扰 |
| 红外接收 | D4 (GPIO2) | |
| 红外发射 | D0 (GPIO16) | |
| 复位按钮 | D1 (GPIO5) / D2 (GPIO4) | 双键用于恢复出厂 |

供电注意：超再生接收模块对电源噪声很敏感，VCC 接 5V（VIN），并在模块电源脚就近加 100nF + 10µF 去耦。

## 四、编译

需要 [PlatformIO](https://platformio.org/)。

```bash
git clone <本仓库地址>
cd OpenMQTTGateway
cp main/secrets.example.h main/secrets.h   # 填入自己的 broker 参数
pio run -e nodemcuv2-rf-ir
```

产物：`.pio/build/nodemcuv2-rf-ir/firmware.bin`

本分支新增的编译目标就是 `nodemcuv2-rf-ir`，其余上游环境未改动。

## 五、烧录

**串口**（CH340，115200）：偏移 `0x0`，Flash 模式 `dout`，容量 4 MB。

**网页 OTA**（板子已联网时）：

```bash
curl -F "update=@firmware.bin" http://<板子IP>/update
```

配置区在 `0x3E0000`~`0x400000`。误刷或想彻底重置时，擦除该区域会丢配网信息，需要重新配网。

## 六、MQTT 主题

默认前缀 `omg/`。网关名不用手动起：固件启动时自动取芯片 MAC 的完整 12 位（去掉冒号、转大写）作为网关名，所以每块板子刷同一份固件也会得到不同主题。例如 MAC 为 `34:94:54:61:B0:84`，网关名就是 `34945461B084`，主题前缀为 `omg/34945461B084`。

网关名和前缀都可以在配置页或 MQTT 命令中修改（网关名留空或填 `auto` 表示恢复按 MAC 自动生成）。下面用 `<网关名>` 指代，例如 `34945461B084`。

| 主题 | 方向 | 说明 |
|---|---|---|
| `.../433toMQTT` | 上行 | 收到的码，以及发射成功的回执，格式 `{"value":N}` |
| `.../RFtoMQTT` | 上行 | 射频诊断/参数，如频率、阈值 |
| `.../commands/MQTTto433` | 下行 | 发射命令，payload `{"value":N}` |
| `.../SYStoMQTT` | 上行 | 系统状态（每 120 秒一次，或收到 `commands/status` 时立即上报） |
| `.../LWT` | 上行 | 在线状态 `online` / `offline` |
| `.../info` | 上行 retained | 上线公告：设备名、MAC、IP、固件版本、前缀、help 地址 |
| `.../help` | 上行 retained | 机器可读的主题说明与发码示例 |
| `.../error` | 上行 | 命令无效时的错误回执 |
| `.../commands/MQTTto433` | 下行 | 发射命令，payload `{"value":N}` |
| `.../commands/MQTTtoSYS/config` | 下行 | 下发配置（JSON） |
| `.../commands/status` | 下行 | 立即上报一次 `SYStoMQTT`（payload 任意） |
| `.../commands/help` | 下行 | 立即重新发布一次 `help`（payload 任意） |

发射命令示例：

```bash
mosquitto_pub -h <broker> -u <user> -P <pass> \
  -t omg/34945461B084/commands/MQTTto433 -m '{"value":12148132}'
```

> 回执代表"这条码已经发出去了"，不代表开关真的动作了。433 单向通信无法确认对端状态。

新设备或调用端不知道怎么用时，直接读 `.../help`（retained，订阅即得）：

```json
{"schema":2,"device":"34945461B084","firmware":"v1.2.1","prefix":"omg/34945461B084/","topics":{...},"errors":[{"code":"bad_json","desc":"..."}],"hardware":{"pins":{"rf_rx":"GPIO0 / D3 (433 接收 DATA)",...}},"maintenance":{...},"troubleshooting":[...],"notes":[...]}
```

命令写错时会收到 `.../error`，例如 `{"err":"bad_json","topic":"/commands/MQTTto433","hint":"payload 须为合法 JSON，例如 {\"value\":12148132}"}`；正常发码时不会发错误消息。

## 七、Home Assistant 接入示例

开关（两态）：

```yaml
mqtt:
  - switch:
      name: "客厅灯"
      state_topic: "omg/34945461B084/433toMQTT"
      command_topic: "omg/34945461B084/commands/MQTTto433"
      value_template: >-
        {% if value_json.value == 12148132 %}on
        {% elif value_json.value == 12148136 %}off
        {% endif %}
      payload_on: "{\"value\":12148132}"
      payload_off: "{\"value\":12148136}"
      state_on: "on"
      state_off: "off"
      qos: 0
      retain: false
```

窗帘/窗（三态，开/停/关）：

```yaml
mqtt:
  - cover:
      name: "客厅窗"
      device_class: curtain
      state_topic: "omg/34945461B084/433toMQTT"
      command_topic: "omg/34945461B084/commands/MQTTto433"
      value_template: >-
        {% if value_json.value == 9662372 %}open
        {% elif value_json.value == 9662369 %}closed
        {% elif value_json.value == 9662370 %}stopped
        {% endif %}
      payload_open: "{\"value\":9662372}"
      payload_close: "{\"value\":9662369}"
      payload_stop: "{\"value\":9662370}"
      state_open: "open"
      state_closed: "closed"
      state_stopped: "stopped"
      qos: 0
      retain: false
```

几个容易踩的坑：

- `retain` 一律用 `false`。`retain: true` 会让命令钉在 broker 上，HA 或网关一重启就重放一次，开关自己乱动。
- 多个开关共用一个 `state_topic`，`value_template` 必须映射成 `on`/`off` 并让不匹配的情况返回空，否则别人的回执会干扰自己的状态。
- YAML 里的 `ON`/`OFF` 不加引号会被解析成布尔值，务必写成 `"ON"`。

## 八、已知限制

- 433 接收端用的是超再生模块时，底噪高、灵敏度差，偶尔会把噪声解成假码；换超外差模块可明显改善。
- 串口日志走 GPIO3，与 433 发射数据脚共用，打印日志时会在 433 上产生短促噪声。
- 433 单向通信，没有真实状态回传。本项目的状态是"发过什么就认为是什么"。
- 配置页不提供 Wi-Fi 与引脚的在线修改。

## 九、许可

本项目遵循 **GNU General Public License v3.0**，全文见 [`LICENSE.txt`](./LICENSE.txt)。

你可以自由使用、修改、再分发，但需遵守 GPL-3.0 的条款：保留版权与许可声明、衍生作品同样以 GPL-3.0 发布、提供对应源码。

## 十、致谢

- 上游项目与全部贡献者：[OpenMQTTGateway](https://github.com/1technophile/OpenMQTTGateway)
- 底层 433 编解码库：[rc-switch](https://github.com/sui77/rc-switch)
- 上游社区论坛：[community.openmqttgateway.com](https://community.openmqttgateway.com)

## 十一、免责声明

- 433 MHz 属于各国免许可频段，但**发射功率、占空比、天线增益受当地无线电管理规定约束**。使用前请确认所在地区的法规要求，因违规使用产生的后果由使用者自行承担。
- 本项目按"现状"提供，不附带任何担保。用于门锁、安防、医疗等场景前请自行评估风险。

---

本 README 仅描述本分支的实际情况。上游功能的完整说明请查阅 [上游文档](https://docs.openmqttgateway.com)。
