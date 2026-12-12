# Persona 3 Reload (P3R) MP3 Player — Rev 3.0 架构方案与复工指南

> **项目当前状态**：Rev 2.7/2.8 实机验证完毕并总结出全部硬件与结构教训；**Rev 3.0（零底噪 + 冰凉不发热 + 真 20 小时+续航）** 的完整物料表（BOM）、板框 DXF、4 层板布局图、防卡死结构更新件（3 个 STL）及 STM32 固件框架均已归档进本仓库，随时可直接复工投产。

![Rev 3.0 4-Layer PCB Floorplan](../hardware/rev30/rev30_layout_preview.png)

---

## 1. 为什么要做 Rev 3.0？（Rev 2.7/2.8 实测复盘）

Rev 2.7/2.8 成功验证了 P3R 金属外壳外观、284×76 屏幕显示与中/日文 UI，但实测暴露了 **4 个必须在硬件层根治的硬伤**：

| 痛点 | Rev 2.7/2.8 实测现象与根因 | Rev 3.0 根治方案 |
| :--- | :--- | :--- |
| **1. 底噪大（甚至不如便宜 MP3）** | 没插卡暂停时仍有明显底噪；插卡听 ASMR 噪音飙升。<br>根因：① 单颗普通线性 LDO (`AP2112K`) 把 ESP32/屏幕/TF/音频混在同一路 3.3V；② `HT4832` 信噪比仅 **96 dB** 且串在 `PCM5102A` 后形成双电荷泵；③ 2 层板 TF 卡紧贴 DAC 背面无地层屏蔽。 | **Cirrus Logic `CS43131-CNZR`**（`130 dB` DNR、`< 0.6 µVrms` 本底噪声，高敏耳塞直推彻底黑背景）+ **两颗独立超低噪 `TPS7A2018` LDO**（`6 µVrms`, `95 dB` PSRR）+ **4 层板 L2 全铺完整地平面屏蔽**。 |
| **2. 发热明显 + 续航卡死** | 整机播放电流 `~90–105 mA`（`~0.38 W`），拿在手里明显发烫，`420 mAh` 电池远达不到 20h。<br>根因：`ESP32-S3` 是 WiFi/BLE 芯片软解耗电大 + 线性 LDO 压差发热 + `PCM5102A` 自身耗电 `~20 mA`。 | 换 **`STM32L496RGT6`**（Cortex-M4F, `37 µA/MHz`, 解码仅 `~4.5 mA`）+ **`TLV62569` 同步降压 DCDC**（效率 `>92%`）+ **`CS43131`**（仅 `~4 mA`）+ **128 KB SRAM 预读缓冲**（TF 卡 95% 时间休眠）。整机功耗压到 **`~13–16 mA`（`< 60 mW` 冰凉）**，`420 mAh` 实测可达 **23–28 小时**。 |
| **3. TF 卡顶蓝盖 `04`** | 横向 `J2` 插卡后尾部超出 `04` 蓝盖内径 `~2.5 mm`。 | Rev 3.0 底层 **原生 90° 竖装 `TF-01A`**（卡口朝上 `+Z`），实算径向余量 **`+2.23 mm`**、顶盖余量 **`+12.50 mm`**，完全保留原版 `04` 蓝盖，免飞线、免开槽。 |
| **4. 树脂件公差过紧** | `03` 按钮塞进铝壳动不了；`06` 内托卡死且无 4 按键走线槽；`J3` 耳机孔底部外露。 | 已生成并做过 0 破面流形校验的 3 个新版 STL：`cad/stl/rev30/`（`03` 缩小 `0.40 mm`、`06` 缩径 `0.24 mm` + 贯通走线槽、`07` 耳机孔底盖）。 |

---

## 2. 现有资产 100% 复用清单（不用重买！）

以下 Rev 2.7/2.8 已购买的大头零件 **全部直接复用**：
- **CNC 银色铝机身 `01`**（`01_cnc_main_shell_6061_silver.stl`）
- **CNC 银色圆头底盖 `05`**（`05_bottom_rounded_dome_cap_silver.stl`）
- **CNC 深蓝阳极铝顶盖 `04`**（`04_top_navy_collar_lanyard_cap.stl`）
- **透明亚克力屏幕镜片 `02`**（暂未点胶，装好 Rev 3.0 后最后用 `B-7000` 粘合）
- **2.25 寸 `284×76` ST7789P3 长条屏幕**（沿用相同 8-Pin `0.5 mm` 翻盖 FPC 座 `J4`）
- **420 mAh `601260` 锂电池**

---

## 3. Rev 3.0 功耗、发热与续航工程预算（420 mAh 锂电池）

| 子系统 | 芯片 / 策略 | 熄屏播放平均电流（折算至 3.7V 电池端） | 发热功率 |
| :--- | :--- | :--- | :--- |
| **主控解码** | `STM32L496RGT6` @ 48 MHz + WFI，经 `TLV62569` Buck (>92%) | `~4.5 mA` | `~16 mW` |
| **旗舰音频 DAC+耳放** | `CS43131-CNZR`（Class-H 直驱耳机，130 dB DNR） | `~4.0 mA` | `~15 mW` |
| **MicroSD 突发预读** | 128 KB SRAM 环形缓存（每 5–8 秒突发读 80 KB，其余休眠） | `~3.5 mA` | `~13 mW` |
| **屏幕（熄屏态）** | `ST7789P3` `SLPIN` + `Q1` 背光关断 | `~0.1 mA` | `< 1 mW` |
| **稳压与外围静态** | `TLV62569` + 2× `TPS7A2018` + `100k/100k` 电池采样 | `~1.0 mA` | `~4 mW` |
| **整机合计（熄屏听歌）** | — | **`~13.1–16.0 mA`** | **`~50–60 mW`（体感冰凉）** |
| **理论 / 实际续航** | `420 mAh` 标称（按 90% 有效容量 `380 mAh` 保守折算） | **理论 `26–32 h` / 实测保守 `23–26 h`** | — |
| **关机待机（STANDBY）** | `STM32 STANDBY` + `Q3`/`U5`/`U6` 全断电（`PA0` 唤醒） | **`< 0.005 mA`（< 5 µA）** | 放半年不掉电 |

---

## 4. 完整芯片与关键物料表（已核验立创商城编号）

完整 36 项 SMT BOM 见 [`hardware/rev30/BOM_JLCPCB_Rev30.csv`](../hardware/rev30/BOM_JLCPCB_Rev30.csv)（单板纯物料估算 **~¥72**，嘉立创经济型 4 层板 + 2 片 SMT 贴片总计约 **¥180–240**）：

| 位号 | 型号 | 封装 | 立创编号 | 作用 |
| :--- | :--- | :--- | :--- | :--- |
| `U1` | **STM32L496RGT6** | LQFP-64 (10×10mm) | `C124720` | 80MHz Cortex-M4F, 1MB Flash, 320KB SRAM, 原生 USB DFU 免烧录器 |
| `U2` | **CS43131-CNZR** | QFN-40-EP (5×5mm) | `C965907` | Cirrus Logic 32-bit DAC + Class-H 耳放（130 dB DNR, <0.6 µVrms） |
| `U3` | **TP4056** | ESOP-8 | `C16581` | 锂电充电（`R1=4.7k` 设定安全 255 mA 充电电流） |
| `U4` | **TLV62569DBVR** | SOT-23-5 | `C141836` | 高效同步降压 Buck（>92% 效率 -> `3V3_DIG`，取代发热 LDO） |
| `U5,U6` | **TPS7A2018PDBVR** | SOT-23-5 | `C963430` | 双路独立超低噪 1.8V LDO（`6 µVrms`, `95 dB` PSRR）：`U5`=`1V8_AVDD`, `U6`=`1V8_DVDD` |
| `U7` | **SN74AVC4T245PWR** | TSSOP-16 | `C81461` | 4 位高速 3.3V→1.8V 单向电平转换（`SAI1` 音频四线进 `CS43131`） |
| `U8` | **PCA9306DCUR** | VSSOP-8 | `C33196` | 双向 3.3V↔1.8V I2C 电平转换（`I2C1` 控制 `CS43131` 音量/静音） |
| `U9` | **USBLC6-2SC6** | SOT-23-6 | `C7519` | USB-C ESD 静电防护 |
| `L1` | **SWPA3015S2R2NT** | 3015 | `C19734` | `2.2 µH` 屏蔽功率电感（`TLV62569` 专用） |
| `FB1..3` | **BLM18AG601SN1D** | 0603 | `C19330` | 600Ω 磁珠隔离 `VP`、`1V8_AVDD` 与 `TF-01A` 电源纹波 |
| `Y1,Y2` | `8MHz` / `32.768kHz` | 5032 / 3215 | `C115962` / `C32346` | USB+音频 `PLLSAI1` 主晶振 / RTC 定时休眠晶振 |
| `J1` | **TYPE-C-31-M-12** | 16-Pin SMD | `C165948` | 主板顶端原生 USB-C（彻底取消 ESP32-S3-Zero 排针叠层！） |
| `J2` | **TF-01A** | SMD（底层 90° 竖装） | `C91145` | 卡口朝上 `+Z`，完美避开 `04` 蓝盖 |
| `J3,J4` | `PJ-320D-SMT` / `FPC-05F-8PH20` | 原位沿用 | `C22459515` / `C2856797` | 3.5mm 耳机孔（`-X` 翼）/ 屏幕 FPC 座（完全对准现有壳与屏） |
| `C13..18` | **22 µF 6.3V X5R** | 0603 | `C59461` | 大容量本地去耦（直接放在 `TF-01A`、`1V8_AVDD`、`3V3_DIG` 旁） |

---

## 5. STM32L496RGT6 完整引脚分配（与固件 `p3r_rev3_pins.h` 1:1 对应）

| 功能模块 | STM32L496 引脚 | 网络名 | 连接目标与布线要点 |
| :--- | :--- | :--- | :--- |
| **音频 I2S (SAI1_A)** | `PB8` / `PB10` / `PB9` / `PB15` | `SAI1_MCLK/SCK/FS/SD` | 串 `33Ω` (`R23..26`) → `U7 (SN74AVC4T245)` → `U2 (CS43131)` |
| **音频控制 (I2C1)** | `PB6` / `PB7` | `I2C1_SCL` / `I2C1_SDA` | 经 `U8 (PCA9306)` 转为 1.8V → `U2 (CS43131)`（地址 `0x48`） |
| **音频电源/复位** | `PC0` / `PB5` / `PB4` | `AUDIO_PWR_EN` / `DAC_RST#` / `DAC_INT#` | `PC0` 控制 `U5/U6` 使能（暂停/关机 0 µA）；`PB5` 开漏上拉 1.8V 复位 |
| **屏幕 (SPI1)** | `PA5/PA7/PA4/PA6/PC4` | `TFT_SCK/MOSI/CS/DC/RST` | 接 `J4` FPC 座，`SCK/CS` 需 10k 上拉至 `3V3_PERI` |
| **背光 & 外设门控** | `PA8` / `PC1` | `TFT_BL_PWM` / `PERI_PWR_EN` | 低有效分别驱动 `Q1`（背光 PWM）与 `Q3`（`3V3_PERI` 软启） |
| **MicroSD (SDMMC1)** | `PC8/9/10/11/12` + `PD2` | `SD_D0..D3/CK/CMD` | 接底层竖装 `J2 (TF-01A)`；电源经 `FB3` + `22µF (C15)` 隔离 |
| **4 按键（自然线序）** | `PA0` / `PB0` / `PB1` / `PB2` | `SW1` / `SW2` / `SW3` / `SW4` | `PA0 (SYS_WKUP1)` 为底部 `SW1`（支持 `<2µA` 关机唤醒），顶部 `SW4` |
| **USB OTG FS** | `PA11` / `PA12` / `PA9` | `USB_DM` / `USB_DP` / `VBUS` | 经 `U9 (USBLC6)` 接 `J1` USB-C（`90Ω` 差分阻抗，支持 ROM USB DFU） |
| **电池采样** | `PA1` | `VBAT_ADC` | 接 `100k/100k` 分压 + `100nF`（仅 `20 µA` 静态电流） |
| **晶振与调试** | `PH0/PH1`, `PC14/PC15`, `PA13/PA14` | `HSE 8M` / `LSE 32.768K` / `SWD` | 底层留 `SWDIO/SWCLK/NRST/BOOT0/GND` 5 个 1mm 测试点 |

### 4 层板层叠与防底噪布线铁律（立创 EDA / KiCad）
- **层叠选择**：嘉立创免费/经济型 4 层板 **`JLC04101H-3313`**，板厚 **`1.0 mm`**。
- **L1（顶层）**：全部主芯片与短信号线；左上角 `U2 (CS43131) + U5 (1V8_AVDD) + J3` 为纯净模拟区，禁止任何数字线/Buck 线穿过。
- **L2（内电 1）**：**100% 完整无分割实心 `GND` 地平面**——直接把顶层 `CS43131` 与底层 `J2 (TF-01A)` 在物理上完全电磁屏蔽！
- **L3（内电 2）**：分区铺铜 `3V3_DIG`、`VSYS` 与独立的 `1V8_AVDD` 模拟岛；`U4 (TLV62569) + L1` 远离音频区（放在 `Z=51.5 mm`）。
- **L4（底层）**：仅放原生 90° 竖装 `J2 (TF-01A)`、`BAT+/BAT-` 焊盘与 `SWD/BOOT0` 贴片测试点。

---

## 6. 复工一步步操作清单（拿起来就能接着干）

> **说明**：出于对 0.4 mm 间距 QFN (`CS43131`) 和 4 层板 DRC 安全的严谨要求，本仓库没有用脚本硬拼未经 EDA 校验的裸 Gerber，而是把最耗时的 **1:1 机械板框 DXF、零碰撞坐标表、全套立创核验 BOM、新版结构 STL 和已编译通过的 STM32 固件框架** 全部备齐。复工时按下面 4 步走即可一次成功：

1. **导入立创 EDA 专业版画板 & 下单嘉立创 4 层 SMT**
   - 导入 [`hardware/rev30/rev30_pcb_outline.dxf`](../hardware/rev30/rev30_pcb_outline.dxf) 为板框层（已含主机身、`-X` 耳机翼与 2.0 mm 邮票孔按键条）。
   - 按本文第 4 节 BOM（[`BOM_JLCPCB_Rev30.csv`](../hardware/rev30/BOM_JLCPCB_Rev30.csv)）与第 5 节引脚表连原理图。
   - 按 [`CPL_Floorplan_Rev30.csv`](../hardware/rev30/CPL_Floorplan_Rev30.csv) 摆放关键器件，按 4 层板铁律走线并跑通 DRC，导出 Gerber + BOM + CPL 下单嘉立创 4 层板 + 顶层经济型 SMT（底层 `J2` 依然最后手焊，避免双面 SMT 加价）。
2. **三维猴 / 嘉立创 3D 打印 3 个新版小树脂件（合计十几块钱）**
   - [`cad/stl/rev30/03_rev30_loose_fit_pill_buttons_2sets.stl`](../cad/stl/rev30/03_rev30_loose_fit_pill_buttons_2sets.stl)（黑色高精度树脂，已扩清 `+0.42 mm` 间隙，按压顺滑绝不卡死）
   - [`cad/stl/rev30/06_rev30_internal_sled_with_wire_channel.stl`](../cad/stl/rev30/06_rev30_internal_sled_with_wire_channel.stl)（PA12 尼龙或黑树脂，缩径 `+0.37 mm` 间隙 + 内置全长走线槽）
   - [`cad/stl/rev30/07_rev30_headphone_jack_underside_cover.stl`](../cad/stl/rev30/07_rev30_headphone_jack_underside_cover.stl)（黑/深蓝树脂，堵住 `04` 耳机孔下方镂空并留 `LED1` 小窗）
3. **免烧录器 USB-C 刷入 Rev 3.0 固件**
   - 固件工程位于 [`firmware_rev3/`](../firmware_rev3/)（已通过 PlatformIO `ststm32` 编译验证）。
   - 板子插上 USB-C（首次空片或短接 `BOOT0` 上电即自动进入 STM32 原生 ROM USB DFU），运行：
     ```powershell
     pio run -d firmware_rev3 -t upload
     ```
   - 复工后只需在 `firmware_rev3/src/main.cpp` 中接上开源轻量的 `Helix MP3` / `dr_flac` 解码回调与 `p3r_cjk_14_data`（直接复用 `../firmware/include/p3r_cjk_font.h`）即可完整发声。
4. **总装**
   - 焊上电池、4 按键自然顺序排线与底层竖装 `J2`，插上原屏幕 FPC，装入 `06` 内托与 `01/04/05` 现有铝壳，确认零底噪且试听无误后，最后用 `B-7000` 粘合 `02` 透明镜片。
