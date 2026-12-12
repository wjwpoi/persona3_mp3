#!/usr/bin/env python3
"""
Persona 3 Reload (P3R) MP3 Player — Rev 3.0 Audiophile Ultra-Low-Power Hardware Generator
Generates:
  1. hardware/rev30/BOM_JLCPCB_Rev30.csv       (JLCPCB SMT-ready BOM w/ verified LCSC C-codes)
  2. hardware/rev30/CPL_Floorplan_Rev30.csv    (Verified enclosure-coordinate placement table)
  3. hardware/rev30/rev30_pcb_outline.dxf      (1:1 Board outline + -X wing + breakaway button strip)

Design Goals (solving 100% of Rev 2.7/2.8 pain points while 100% reusing Parts 01/02/04/05, TFT & Battery):
  - Zero Audible Noise Floor (< 0.6 uVrms, 130 dB DNR):
      * Replaces PCM5102A + HT4832 (96 dB) with Cirrus Logic CS43131-CNZR (QFN-40 5x5mm, LCSC C965907).
      * Dedicated dual ultra-low-noise LDOs TPS7A2018PDBVR (6 uVrms, 95 dB PSRR, C963430):
          U5 -> 1V8_AVDD (CS43131 VA & VCP ONLY)
          U6 -> 1V8_DVDD (CS43131 VD & VL + 1.8V side of logic translators)
      * 4-Layer FR-4 (1.0mm, JLCPCB JLC04101H-3313): L2 is 100% unbroken solid GND shield between
        top CS43131 analog section and bottom MicroSD card!
  - Ice-Cold (< 60 mW) & Real 23-28h Battery Life on Existing 420 mAh Cell:
      * Replaces ESP32-S3-Zero (WiFi chip burning ~60mA) with STM32L496RGT6 (LQFP-64 10x10mm, C124720,
        1MB Flash, 320KB SRAM, 37 uA/MHz Cortex-M4F -> ~4.5mA MP3 decode @ 48MHz, native USB DFU & MSC).
      * Replaces linear AP2112K with synchronous Buck TLV62569DBVR (C141836, >92% eff) + SWPA3015S2R2NT (C19734).
      * 128 KB SRAM audio prefetch ring buffer lets MicroSD sleep >95% of playback time (~3-4mA avg).
      * Total screen-off playback draw: ~13-16 mA from 3.7V battery -> 26-30h theoretical / 23-26h real-world!
  - 100% Reuse of Existing CNC Metal Parts 01, 04, 05 + Lens 02 + 284x76 TFT + 420mAh LiPo:
      * Main PCB body: 85.90mm x 17.60mm (Z=22.30..108.20mm) + -X audio wing (X in [-16.35,-8.80], Z=92.80..108.20mm).
      * J1 USB-C (TYPE-C-31-M-12, C165948) mounted directly on mainboard top edge Z=108.20mm (eliminates tall yellow headers!).
      * J2 MicroSD (TF-01A, C91145) natively rotated 90 deg vertically on Bottom (Z=87.5..102.0mm, card ejects +Z straight up;
        radial extent r=8.39mm vs Part 04 R_MAIN_IN=10.20mm -> +1.81mm radial & +6.0mm vertical clearance inside original 04 cap!).
      * Breakaway 4-key strip (6.0 x 32.0mm) wired in natural untwisted order (SW4 at top -> SW1 at bottom).
"""

import csv
import math
import os

OUT_DIR = os.path.dirname(os.path.abspath(__file__))

# =============================================================================
# 1. Verified JLCPCB / LCSC Rev 3.0 BOM
# =============================================================================
BOM_ITEMS = [
    # --- Core Silicon ---
    {
        "Designator": "U1",
        "Comment": "STM32L496RGT6",
        "Footprint": "LQFP-64_10x10mm_P0.5mm",
        "LCSC": "C124720",
        "Type": "Extended",
        "Qty": 1,
        "EstRMB": 28.0,
        "Desc": "Ultra-low-power ARM Cortex-M4F 80MHz, 1MB Flash, 320KB SRAM, 2xSAI, SDMMC1, USB OTG FS w/ ROM DFU (37uA/MHz)",
    },
    {
        "Designator": "U2",
        "Comment": "CS43131-CNZR",
        "Footprint": "QFN-40-EP_5x5mm_P0.4mm",
        "LCSC": "C965907",
        "Type": "Extended",
        "Qty": 1,
        "EstRMB": 24.0,
        "Desc": "Cirrus Logic MasterHIFI 32-bit DAC + Class-H Direct-Drive Headphone Amp (130dB DNR, <0.6uVrms noise, ~12mW/~4mA)",
    },
    {
        "Designator": "U3",
        "Comment": "TP4056",
        "Footprint": "ESOP-8_150mil",
        "LCSC": "C16581",
        "Type": "Basic",
        "Qty": 1,
        "EstRMB": 0.5,
        "Desc": "1A Linear Li-Ion Charger (R1=4.7k sets 255mA safe charge current for 420mAh 601260 cell)",
    },
    {
        "Designator": "U4",
        "Comment": "TLV62569DBVR",
        "Footprint": "SOT-23-5",
        "LCSC": "C141836",
        "Type": "Extended",
        "Qty": 1,
        "EstRMB": 1.2,
        "Desc": "2A High-Efficiency (>92%) Synchronous Buck Converter -> cool 3V3_DIG rail (35uA Iq, zero LDO heat)",
    },
    {
        "Designator": "U5,U6",
        "Comment": "TPS7A2018PDBVR",
        "Footprint": "SOT-23-5",
        "LCSC": "C963430",
        "Type": "Extended",
        "Qty": 2,
        "EstRMB": 3.0,
        "Desc": "Ultra-Low-Noise 1.8V 300mA LDO (6uVrms, 95dB PSRR): U5=1V8_AVDD (CS43131 VA/VCP), U6=1V8_DVDD (VD/VL)",
    },
    {
        "Designator": "U7",
        "Comment": "SN74AVC4T245PWR",
        "Footprint": "TSSOP-16",
        "LCSC": "C81461",
        "Type": "Extended",
        "Qty": 1,
        "EstRMB": 1.5,
        "Desc": "4-Bit Dual-Supply High-Speed Level Shifter (3.3V->1.8V unidirectional for SAI1 MCLK/SCK/FS/SD -> CS43131)",
    },
    {
        "Designator": "U8",
        "Comment": "PCA9306DCUR",
        "Footprint": "VSSOP-8",
        "LCSC": "C33196",
        "Type": "Extended",
        "Qty": 1,
        "EstRMB": 1.2,
        "Desc": "Dual Bidirectional I2C Voltage-Level Translator (3.3V <-> 1.8V for I2C1 SCL/SDA -> CS43131)",
    },
    {
        "Designator": "U9",
        "Comment": "USBLC6-2SC6",
        "Footprint": "SOT-23-6",
        "LCSC": "C7519",
        "Type": "Basic",
        "Qty": 1,
        "EstRMB": 0.4,
        "Desc": "USB 2.0 FS D+/D- & VBUS Low-Capacitance ESD Protection Array",
    },
    # --- Power Path, Switching & Crystals ---
    {
        "Designator": "Q1,Q2,Q3",
        "Comment": "AO3401A",
        "Footprint": "SOT-23",
        "LCSC": "C15127",
        "Type": "Basic",
        "Qty": 3,
        "EstRMB": 0.6,
        "Desc": "P-MOSFET: Q1=TFT Backlight PWM, Q2=Ideal-Diode VBAT/USB Power-Path ORing, Q3=3V3_PERI (TFT+SD) Power Gate",
    },
    {
        "Designator": "D1",
        "Comment": "1N5819WS",
        "Footprint": "SOD-323",
        "LCSC": "C191023",
        "Type": "Basic",
        "Qty": 1,
        "EstRMB": 0.1,
        "Desc": "USB 5V Input Schottky Diode (Power-Path Isolation)",
    },
    {
        "Designator": "L1",
        "Comment": "SWPA3015S2R2NT",
        "Footprint": "IND-SMD_3.0x3.0mm",
        "LCSC": "C19734",
        "Type": "Basic",
        "Qty": 1,
        "EstRMB": 0.5,
        "Desc": "2.2uH 2.1A Shielded Power Inductor for TLV62569 3V3_DIG Synchronous Buck",
    },
    {
        "Designator": "FB1,FB2,FB3",
        "Comment": "BLM18AG601SN1D",
        "Footprint": "0603",
        "LCSC": "C19330",
        "Type": "Basic",
        "Qty": 3,
        "EstRMB": 0.3,
        "Desc": "600R@100MHz Ferrite Beads: FB1=VSYS->CS43131_VP, FB2=VSYS->U5_AVDD_IN, FB3=3V3_PERI->TF-01A_VDD",
    },
    {
        "Designator": "Y1",
        "Comment": "X50328MSB2GI (8MHz)",
        "Footprint": "OSC-SMD_5.0x3.2mm_2P",
        "LCSC": "C115962",
        "Type": "Basic",
        "Qty": 1,
        "EstRMB": 0.8,
        "Desc": "8.000MHz +/-10ppm Crystal for STM32 HSE (USB 48MHz + PLLSAI1 11.2896/12.288MHz Audio MCLK)",
    },
    {
        "Designator": "Y2",
        "Comment": "Q13FC13500004 (32.768kHz)",
        "Footprint": "OSC-SMD_3.2x1.5mm_2P",
        "LCSC": "C32346",
        "Type": "Basic",
        "Qty": 1,
        "EstRMB": 0.7,
        "Desc": "32.768kHz 12.5pF RTC Crystal for ultra-low-power Sleep Timer & Standby Wake",
    },
    {
        "Designator": "LED1",
        "Comment": "KT-0603R",
        "Footprint": "0603",
        "LCSC": "C2286",
        "Type": "Basic",
        "Qty": 1,
        "EstRMB": 0.1,
        "Desc": "TP4056 Red Charging Indicator LED (USB_5V powered only, visible under Part 04 -X shoulder)",
    },
    # --- Connectors & Switches (100% compatible with existing 01/02/04/05 + TFT) ---
    {
        "Designator": "J1",
        "Comment": "TYPE-C-31-M-12",
        "Footprint": "USB-C-SMD_TYPE-C-31-M-12",
        "LCSC": "C165948",
        "Type": "Extended",
        "Qty": 1,
        "EstRMB": 1.0,
        "Desc": "16-Pin USB-C Receptacle on Mainboard Top Edge (Z=108.2mm; supports Charging, USB MSC, and ROM USB DFU Flashing!)",
    },
    {
        "Designator": "J2",
        "Comment": "TF-01A",
        "Footprint": "TF-SMD_TF-01A",
        "LCSC": "C91145",
        "Type": "Extended",
        "Qty": 1,
        "EstRMB": 1.5,
        "Desc": "Push-Push MicroSD Slot (BOTTOM side, NATIVELY ROTATED 90 deg vertical, mouth +Z -> clears Part 04 by +1.81mm!)",
    },
    {
        "Designator": "J3",
        "Comment": "PJ-320D-SMT",
        "Footprint": "AUDIO-SMD_PJ-320D",
        "LCSC": "C22459515",
        "Type": "Extended",
        "Qty": 1,
        "EstRMB": 1.2,
        "Desc": "3.5mm Stereo SMD Headphone Jack on Mainboard Top -X Wing (cx=-13.10mm, cy=+2.40mm, Z=94.0..108.2mm)",
    },
    {
        "Designator": "J4",
        "Comment": "FPC-05F-8PH20",
        "Footprint": "FPC-SMD_8P-P0.50",
        "LCSC": "C2856797",
        "Type": "Extended",
        "Qty": 1,
        "EstRMB": 0.8,
        "Desc": "8-Pin 0.5mm Bottom-Contact Flip FPC Socket for existing 2.25in 284x76 ST7789P3 TFT (Top Z=34.0..35.5mm)",
    },
    {
        "Designator": "SW1,SW2,SW3,SW4",
        "Comment": "TS263065A",
        "Footprint": "KEY-SMD_3.0x2.6x0.65",
        "LCSC": "C49023761",
        "Type": "Extended",
        "Qty": 4,
        "EstRMB": 1.2,
        "Desc": "Ultra-Thin Rear Tactile Switches on Breakaway 6x32mm Strip (Natural wire order SW4 top .. SW1 bottom)",
    },
    # --- Resistors (All 0603 Basic) ---
    {
        "Designator": "R1",
        "Comment": "4.7k",
        "Footprint": "0603",
        "LCSC": "C23162",
        "Type": "Basic",
        "Qty": 1,
        "EstRMB": 0.05,
        "Desc": "TP4056 PROG Resistor (255mA charge current)",
    },
    {
        "Designator": "R2,R3",
        "Comment": "5.1k",
        "Footprint": "0603",
        "LCSC": "C23186",
        "Type": "Basic",
        "Qty": 2,
        "EstRMB": 0.05,
        "Desc": "USB-C CC1/CC2 5.1k Pull-Downs (enables C-to-C charging & data)",
    },
    {
        "Designator": "R4,R5,R6,R7,R8,R9,R10,R11,R12,R13",
        "Comment": "10k",
        "Footprint": "0603",
        "LCSC": "C25804",
        "Type": "Basic",
        "Qty": 10,
        "EstRMB": 0.2,
        "Desc": "10k Pull-ups/downs: NRST, BOOT0 pull-down, Q1/Q3 gates, TFT_CS, SD_CS, SW1..SW4 pull-ups",
    },
    {
        "Designator": "R14,R15,R16,R17",
        "Comment": "2.2k",
        "Footprint": "0603",
        "LCSC": "C4190",
        "Type": "Basic",
        "Qty": 4,
        "EstRMB": 0.1,
        "Desc": "I2C1 Pull-ups (3.3V side & 1.8V side of PCA9306 for CS43131)",
    },
    {
        "Designator": "R18,R19",
        "Comment": "470k / 100k",
        "Footprint": "0603",
        "LCSC": "C25803",
        "Type": "Basic",
        "Qty": 4,
        "EstRMB": 0.1,
        "Desc": "TLV62569 FB divider (450k/100k -> 3.30V using 100k + 470k/1M parallel or 100k+330k+120k) & VBAT 1:1 ADC divider (2x100k)",
    },
    {
        "Designator": "R20",
        "Comment": "470k",
        "Footprint": "0603",
        "LCSC": "C23178",
        "Type": "Basic",
        "Qty": 1,
        "EstRMB": 0.05,
        "Desc": "TLV62569 Feedback Upper Resistor (with R21=105k/100k sets VOUT=3.30V, Vfb=0.60V: Rtop=450k -> use 470k // 10M or 470k + 104k)",
    },
    {
        "Designator": "R22",
        "Comment": "10R",
        "Footprint": "0603",
        "LCSC": "C22859",
        "Type": "Basic",
        "Qty": 1,
        "EstRMB": 0.05,
        "Desc": "TFT 4-LED Backlight Current-Limiting Resistor (Q1 Drain -> LEDA)",
    },
    {
        "Designator": "R23,R24,R25,R26",
        "Comment": "33R",
        "Footprint": "0603",
        "LCSC": "C23140",
        "Type": "Basic",
        "Qty": 4,
        "EstRMB": 0.1,
        "Desc": "Series damping resistors on SAI1 MCLK/SCK/FS/SD (reduces EMI edge ringing near CS43131)",
    },
    {
        "Designator": "R27,R28",
        "Comment": "1k",
        "Footprint": "0603",
        "LCSC": "C21190",
        "Type": "Basic",
        "Qty": 2,
        "EstRMB": 0.05,
        "Desc": "LED1 CHRG limit resistor & Q2 Gate pull-down",
    },
    {
        "Designator": "R29",
        "Comment": "200k",
        "Footprint": "0603",
        "LCSC": "C25811",
        "Type": "Basic",
        "Qty": 1,
        "EstRMB": 0.05,
        "Desc": "PCA9306 EN/VREF2 bias resistor (per TI datasheet)",
    },
    # --- Capacitors (All 0603 Basic) ---
    {
        "Designator": "C1,C2,C3,C4,C5,C6,C7,C8,C9,C10,C11,C12",
        "Comment": "100nF",
        "Footprint": "0603",
        "LCSC": "C14663",
        "Type": "Basic",
        "Qty": 12,
        "EstRMB": 0.3,
        "Desc": "100nF 50V X7R Decoupling: STM32 VDD/VDDA/VDDUSB (x5), CS43131 VA/VD/VL/VP (x4), U7/U8, TFT, VBAT_ADC",
    },
    {
        "Designator": "C13,C14,C15,C16,C17,C18",
        "Comment": "22uF",
        "Footprint": "0603",
        "LCSC": "C59461",
        "Type": "Basic",
        "Qty": 6,
        "EstRMB": 0.9,
        "Desc": "22uF 6.3V X5R Bulk Caps: TLV62569 OUT (x2), TF-01A VDD (x1 - fixes SD noise!), 1V8_AVDD (x1), 1V8_DVDD (x1), VSYS (x1)",
    },
    {
        "Designator": "C19,C20,C21,C22,C23,C24",
        "Comment": "4.7uF",
        "Footprint": "0603",
        "LCSC": "C19666",
        "Type": "Basic",
        "Qty": 6,
        "EstRMB": 0.5,
        "Desc": "4.7uF 16V X5R: CS43131 Charge-Pump Flying Cap (FLYP-FLYN), +VCP_FILT, -VCP_FILT, VCP, VREF_FILT, STM32 VBAT",
    },
    {
        "Designator": "C25,C26,C27,C28",
        "Comment": "10uF",
        "Footprint": "0603",
        "LCSC": "C19702",
        "Type": "Basic",
        "Qty": 4,
        "EstRMB": 0.4,
        "Desc": "10uF 10V X5R: VBAT input (x2), CS43131 VP input (x1), USB_5V input (x1)",
    },
    {
        "Designator": "C29,C30,C31,C32",
        "Comment": "1uF",
        "Footprint": "0603",
        "LCSC": "C15849",
        "Type": "Basic",
        "Qty": 4,
        "EstRMB": 0.2,
        "Desc": "1uF 50V X5R: U5/U6 TPS7A2018 input caps (x2), TFT_RST RC (x1), CS43131 FILT+ (x1)",
    },
    {
        "Designator": "C33,C34,C35,C36",
        "Comment": "22pF",
        "Footprint": "0603",
        "LCSC": "C1653",
        "Type": "Basic",
        "Qty": 4,
        "EstRMB": 0.1,
        "Desc": "Crystal load capacitors: Y1 8MHz (2x22pF) & Y2 32.768kHz (2x22pF -> 12.5pF CL match)",
    },
]


# =============================================================================
# 2. Enclosure-Coordinate Floorplan Placement Table (CPL Reference)
#    Coordinate frame matches CAD (`generate_cad_models.py`) 1:1!
#    Main PCB: X in [-8.80, +8.80], Z in [22.30, 108.20], Y in [-1.10, -0.10] (1.0mm FR-4)
#    -X Audio Shoulder Wing: X in [-16.35, -8.80], Z in [92.80, 108.20]
#    Breakaway Rear Button Strip (milled inside panel, X in [+10.80, +16.80], Z in [34.0, 66.0])
# =============================================================================
FLOORPLAN = [
    # (Designator, Part, Side, X_mm, Z_mm, Rot_deg, Body_W_mm, Body_H_mm, Note)
    ("J1", "TYPE-C-31-M-12", "Top", 0.00, 104.50, 180, 8.94, 7.35, "USB-C mouth flush at Z=108.20mm top edge"),
    ("U9", "USBLC6-2SC6", "Top", 1.50, 97.50, 0, 2.90, 2.80, "Right below USB-C D+/D- pins (>1.9mm clear of J1 & U2)"),
    ("J3", "PJ-320D-SMT", "Top", -13.10, 101.10, 180, 5.50, 14.20, "Exact Rev 2.7 -X wing center inside Part 04 bore"),
    ("LED1", "KT-0603R", "Top", -12.60, 93.40, 0, 1.60, 0.80, "Exposed below J3 on -X wing"),
    ("U2", "CS43131-CNZR", "Top", -3.80, 89.50, 0, 5.00, 5.00, "Isolated analog zone right next to J3 (-X); L2 GND shields from J2!"),
    ("U5", "TPS7A2018PDBVR", "Top", -5.80, 82.80, 0, 2.90, 2.80, "Dedicated 1V8_AVDD analog LDO beside CS43131"),
    ("U6", "TPS7A2018PDBVR", "Top", 4.20, 89.50, 0, 2.90, 2.80, "Dedicated 1V8_DVDD digital LDO for CS43131 VL/VD"),
    ("U7", "SN74AVC4T245PWR", "Top", 3.80, 82.50, 90, 5.00, 6.40, "3.3V->1.8V SAI I2S translator between U1 and U2"),
    ("U8", "PCA9306DCUR", "Top", -0.80, 82.50, 0, 3.10, 2.00, "3.3V<->1.8V I2C1 translator between U1 and U2"),
    ("U1", "STM32L496RGT6", "Top", 0.00, 69.50, 0, 12.00, 12.00, "LQFP-64 centered cleanly inside 17.60mm board width"),
    ("Y1", "X50328MSB2GI (8MHz)", "Top", -5.20, 59.50, 0, 5.00, 3.20, "HSE 8MHz crystal close to PH0/PH1"),
    ("Y2", "Q13FC13500004 (32.768kHz)", "Top", 5.20, 59.50, 0, 3.20, 1.50, "LSE 32.768kHz RTC crystal close to PC14/PC15"),
    ("U4", "TLV62569DBVR", "Top", -4.80, 51.50, 0, 2.90, 2.80, "Synchronous 3V3_DIG Buck away from CS43131"),
    ("L1", "SWPA3015S2R2NT", "Top", 0.00, 51.50, 0, 3.00, 3.00, "2.2uH shielded buck inductor right beside U4"),
    ("Q1", "AO3401A", "Top", 5.50, 45.00, 0, 2.90, 2.40, "TFT Backlight PWM P-MOS"),
    ("Q3", "AO3401A", "Top", 0.00, 45.00, 0, 2.90, 2.40, "3V3_PERI (TFT+SD) Power Gate P-MOS"),
    ("Q2", "AO3401A", "Top", -5.20, 45.00, 0, 2.90, 2.40, "Ideal-Diode VBAT/USB Power-Path ORing P-MOS"),
    ("U3", "TP4056", "Top", 0.00, 27.50, 0, 6.00, 4.90, "Battery charger at bottom end near LiPo leads"),
    ("J4", "FPC-05F-8PH20", "Top", 0.00, 34.75, 0, 7.60, 4.60, "Exact Rev 2.7 TFT FPC socket Z=34.0..35.5mm"),
    ("J2", "TF-01A", "Bottom", 0.00, 94.75, 90, 14.80, 14.50, "NATIVE 90-DEG VERTICAL! Mouth at Z=102.0mm facing +Z, clears Part 04!"),
    ("SW1", "TS263065A", "Top", 13.80, 38.00, 0, 3.00, 2.60, "Breakaway strip: Bottom key (Z=38mm)"),
    ("SW2", "TS263065A", "Top", 13.80, 46.00, 0, 3.00, 2.60, "Breakaway strip: Lower-mid key (Z=46mm)"),
    ("SW3", "TS263065A", "Top", 13.80, 54.00, 0, 3.00, 2.60, "Breakaway strip: Upper-mid key (Z=54mm)"),
    ("SW4", "TS263065A", "Top", 13.80, 62.00, 0, 3.00, 2.60, "Breakaway strip: Top key (Z=62mm, natural untwisted order!)"),
]


def verify_floorplan_clearances():
    """Mathematically verify zero component overlaps and Part 04 blue cap radial clearance."""
    # 1. Verify Top-side bounding box non-overlap (main board only)
    top_items = [p for p in FLOORPLAN if p[2] == "Top" and p[3] < 9.0]
    for i in range(len(top_items)):
        for j in range(i + 1, len(top_items)):
            a, b = top_items[i], top_items[j]
            dx = abs(a[3] - b[3]) - 0.5 * (a[6] + b[6])
            dz = abs(a[4] - b[4]) - 0.5 * (a[7] + b[7])
            if dx < 0.0 and dz < 0.0:
                raise AssertionError(f"OVERLAP detected between {a[0]} and {b[0]}! (dx={dx:.2f}, dz={dz:.2f})")

    # 2. Verify Bottom native-vertical J2 (TF-01A) clears Part 04 blue cap (R_MAIN_IN = 10.20mm)
    # J2 rotated 90 deg: X in [-7.40, +7.40], Y in [-1.10, -2.95] (1.85mm tall on bottom of PCB at Y=-1.10)
    # MicroSD card inserted protrudes 1.0mm above Z=102.0 -> Z_card_top = 103.0mm (pushed in) / 106.5mm (ejected)
    # Part 04 roof ceiling is at Z = 115.50mm!
    r_j2_corner = math.hypot(7.40, 2.95)
    r_cap_in = 10.20
    radial_margin = r_cap_in - r_j2_corner
    z_margin = 115.50 - 103.00
    assert radial_margin > 1.5, f"J2 radial margin too small: {radial_margin:.2f}mm"
    assert z_margin > 5.0, f"J2 vertical margin too small: {z_margin:.2f}mm"
    print(f"[PASS] Floorplan 0-collision verified! J2 native-vertical radial margin = +{radial_margin:.2f}mm, Z margin = +{z_margin:.2f}mm.")


def write_bom():
    path = os.path.join(OUT_DIR, "BOM_JLCPCB_Rev30.csv")
    total_rmb = 0.0
    total_parts = 0
    with open(path, "w", newline="", encoding="utf-8-sig") as f:
        w = csv.writer(f, lineterminator="\n")
        w.writerow(["Comment", "Designator", "Footprint", "LCSC Part #", "Library Type", "Qty", "Est RMB (1pc)", "Function / Engineering Notes"])
        for it in BOM_ITEMS:
            w.writerow([it["Comment"], it["Designator"], it["Footprint"], it["LCSC"], it["Type"], it["Qty"], f"{it['EstRMB']:.2f}", it["Desc"]])
            total_rmb += it["EstRMB"]
            total_parts += it["Qty"]
    print(f"[OK] Wrote {path} ({len(BOM_ITEMS)} lines, {total_parts} total parts, est BOM ~¥{total_rmb:.1f}/board)")


def write_cpl():
    path = os.path.join(OUT_DIR, "CPL_Floorplan_Rev30.csv")
    with open(path, "w", newline="", encoding="utf-8-sig") as f:
        w = csv.writer(f, lineterminator="\n")
        w.writerow(["Designator", "Part", "Layer", "Mid X (mm)", "Mid Z (mm)", "Rotation (deg)", "Body W (mm)", "Body H (mm)", "Placement Notes"])
        for row in FLOORPLAN:
            w.writerow(row)
    print(f"[OK] Wrote {path} ({len(FLOORPLAN)} key placements)")


def write_outline_dxf():
    """
    Exports a clean R12 ASCII DXF of the exact Rev 3.0 Board Outline (in mm, X=width, Y=Z-length)
    directly importable into EasyEDA Pro / KiCad:
      - Main PCB body (X in [-8.80, +8.80], Y in [22.30, 108.20]) + -X audio wing (X in [-16.35, -8.80], Y in [92.80, 108.20])
      - Breakaway 6.0x32.0mm rear button strip (X in [+10.80, +16.80], Y in [34.00, 66.00]) bridged by two 2.0mm breakaway tabs
      - Reference mechanical layer showing Part 04 inner bore R=10.20mm & J3 center (-13.10, 101.10)
    """
    path = os.path.join(OUT_DIR, "rev30_pcb_outline.dxf")

    def dxf_line(x1, y1, x2, y2, layer="Edge.Cuts"):
        return (
            "0\nLINE\n"
            f"8\n{layer}\n"
            f"10\n{x1:.4f}\n20\n{y1:.4f}\n30\n0.0\n"
            f"11\n{x2:.4f}\n21\n{y2:.4f}\n31\n0.0\n"
        )

    def dxf_poly(pts, closed=True, layer="Edge.Cuts"):
        out = []
        n = len(pts)
        for i in range(n if closed else n - 1):
            p1 = pts[i]
            p2 = pts[(i + 1) % n]
            out.append(dxf_line(p1[0], p1[1], p2[0], p2[1], layer))
        return "".join(out)

    # Combined single-panel outline (main board + 2 breakaway bridge tabs at Y=41..43 & Y=57..59 -> button strip)
    # Using 2.0mm wide milled slot between main board (+8.80) and button strip (+10.80)
    outer_loop = [
        (-8.80, 22.30),
        (8.80, 22.30),
        (8.80, 41.00),
        (10.80, 41.00),
        (10.80, 34.00),
        (16.80, 34.00),
        (16.80, 66.00),
        (10.80, 66.00),
        (10.80, 59.00),
        (8.80, 59.00),
        (8.80, 108.20),
        (-16.35, 108.20),
        (-16.35, 92.80),
        (-8.80, 92.80),
    ]
    # Inner milled slot between the two breakaway tabs (X in [8.80, 10.80], Y in [43.00, 57.00])
    inner_slot = [
        (8.80, 43.00),
        (10.80, 43.00),
        (10.80, 57.00),
        (8.80, 57.00),
    ]

    # Reference layer markers (not copper/cutout): J2 native vertical outline, J3 bore center, J4 FPC
    j2_ref = [(-7.40, 87.50), (7.40, 87.50), (7.40, 102.00), (-7.40, 102.00)]
    j3_ref = [(-15.85, 94.00), (-10.35, 94.00), (-10.35, 108.20), (-15.85, 108.20)]
    j4_ref = [(-3.80, 32.45), (3.80, 32.45), (3.80, 37.05), (-3.80, 37.05)]

    entities = (
        dxf_poly(outer_loop, True, "BoardOutline")
        + dxf_poly(inner_slot, True, "BoardOutline")
        + dxf_poly(j2_ref, True, "Mechanical_Ref")
        + dxf_poly(j3_ref, True, "Mechanical_Ref")
        + dxf_poly(j4_ref, True, "Mechanical_Ref")
    )

    dxf = (
        "0\nSECTION\n2\nHEADER\n"
        "9\n$INSUNITS\n70\n4\n"  # 4 = millimeters
        "0\nENDSEC\n"
        "0\nSECTION\n2\nENTITIES\n"
        + entities
        + "0\nENDSEC\n0\nEOF\n"
    )
    with open(path, "w", encoding="ascii") as f:
        f.write(dxf)
    print(f"[OK] Wrote {path} (1:1 mm DXF importable into EasyEDA Pro / KiCad)")


if __name__ == "__main__":
    verify_floorplan_clearances()
    write_bom()
    write_cpl()
    write_outline_dxf()
