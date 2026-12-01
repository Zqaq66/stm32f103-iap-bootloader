# STM32F103 IAP Bootloader 与串口升级上位机

在 STM32F103C8（Cortex-M3，64 KB Flash / 20 KB SRAM）上实现的 IAP 固件升级方案：
**bootloader 常驻前 16 KB，app 跑在 0x08004000**，通过串口把 `app.bin` 灌进 Flash，校验通过后直接跳转运行；
app 也可以主动"举手"请求升级（写备份寄存器 + 软复位）。

- 下位机：标准外设库（SPL），`bootloader/` 与 `app/` 两个独立 Keil 工程
- 上位机：`host_uploader.py`（Python + pyserial）
- 通信：USART1 PA9(TX) / PA10(RX)，9600 8N1

## Flash 分区

| 区域 | 地址 | 大小 | 说明 |
|---|---|---|---|
| bootloader | `0x08000000` | 16 KB | 上电先跑它，判定 app 有效性 |
| app | `0x08004000` | 47 KB | 应用区，工程里 IROM1 Start 必须一致 |
| 参数页 | `0x0800FC00` | 1 KB（只用前 20 B） | `magic / app_len / app_crc / version` |

`param_t.magic` 必须在 len/crc 之后**最后写**：写完 magic 这份参数才算可信，所以升级中途掉电不会被误判成"app 有效"。

## 上电流程（0 秒开机）

```
上电
 ├─ 读便签 BKP->DR1 == 0xA5A5 ?  → 是：进升级模式（app 举过手）
 └─ 否 → app_image_valid()：读参数页 magic + 长度 + 从 Flash 读回续算 CRC32
          ├─ 有效 → iap_jump_to_app()   （全程一句 Delay 都没有）
          └─ 无效 / CRC 不符 → 停在升级模式，等上位机
```

`iap_jump_to_app()` 里做的事，顺序不能换：
校验向量表栈顶（落在 20 KB RAM 内且 4 字节对齐）→ 关总中断 → 停 SysTick → 清 NVIC ICER/ICPR → `SCB->VTOR = 0x08004000` → `__set_MSP(sp)` → 跳到 `vec[1]`。

app 里同样会 `SCB->VTOR = APP_ADDR`，保证 app 被仿真器单独起来时中断也走自己的向量表。

## 串口升级协议

| 步骤 | 上位机 → 下位机 | 下位机 → 上位机 |
|---|---|---|
| 1 同步 | 反复发 `'U'`（最多 8 s） | `SYNC` |
| 2 包头 | `'P'` + `len(4)` + `crc32(4)`，小端，共 10 字节 | `SEND`（此时已擦完页） |
| 3 数据 | `len` 个字节 | — |
| 4 结果 | — | `[UPD] OK` / `FAIL` |

下位机收数据时**攒满 1 KB 写一页**（`FLASH_ProgramHalfWord`，半字编程），写完全片再从 Flash 读回分块续算 CRC32，和上位机给的 CRC 对账。

升级七步：同步收包头 → 清 magic → 按页擦 app 区 → 收数据写 Flash → 整片 CRC → 写参数页（magic 最后）→ 跳转。

## 目录

```
bootloader/            bootloader 工程（Keil）
  User/main.c          上电流程：便签 → 判 app → 跳转 / 落升级模式
  User/updater.c       串口升级七步、参数页读/清/存、整片 CRC32
  User/iap.c           跳转：向量表校验、清中断、VTOR、设 MSP
  User/flash_ops.c     页擦除 / 半字编程 / 缓冲读 / CRC32 续算
  User/ring.c          串口环形缓冲（中断收、主循环取）
  Hardware/Serial.c    串口驱动与 printf 重定向
app/                   app 工程（Keil），IROM1 从 0x08004000 开始
  User/main.c          每 500 ms 打 [APP] alive；收到 'U' → 写 BKP->DR1 → NVIC_SystemReset()
host_uploader.py       上位机：分包发送 + 超时重试 + CRC32
1_烧bootloader.bat     ST-Link 烧 bootloader
2_升级app_串口.bat     跑上位机，把 app.bin 灌进去
3_烧app_STLink.bat     应急：直接用 ST-Link 烧 app
```

## 构建与使用

1. `1_烧bootloader.bat` —— 先把 bootloader 烧进板子（只需一次）
2. 编译 app 工程，`build.bat` 会顺带生成 `app/Objects/app.bin`
3. 插好 CH340，改 `2_升级app_串口.bat` 里的 COM 口，运行它
4. 成功判据：`[UPD] crc ok` → `[APP] alive 0 1 2 ...`

app 运行中想升级：串口发一个 `U`，app 写便签后软复位，bootloader 看到便签直接进升级模式。

## 已知限制

- **单区升级**：没有备份区，擦除 / 写入过程中掉电，app 会变成无效镜像，只能重新用 ST-Link 烧（参数页的 magic 机制保证的是"坏固件不会被当成好固件跳转"，不是回滚）。
- 波特率固定 9600（约 960 B/s），升级 47 KB 约 1 分钟；提到 115200 要同时改 `Serial.c` 的 `USART_BaudRate` 和上位机的 `BAUD`，未做。
- `app/build.bat`、`bootloader/build.bat` 里写的是本机 Keil 路径（`D:/keil5/UV4/UV4.exe`），换机器要改。
- 未做固件加密 / 签名校验（CRC32 只防传输错误，不防篡改）。
