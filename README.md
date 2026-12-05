# ATmega128 블루투스 쿼드콥터 드론

ATmega128A 마이크로프로세서 실험 기말 텀 프로젝트(2인 자유 작품, 김채운·배성진).
노트북의 Tera Term에서 블루투스(HC-06)로 조종하는 쿼드콥터 드론을 만듭니다. 유선(USB-UART) 조종도 예비로 지원합니다.

![드론 프레임](frame/Drone.png)

## 목표 동작
- 수평 유지(MPU-6050 + 상보 필터 + 3축 PID)
- 상승·하강(HC-SR04 초음파 고도 측정)
- 전진, 제자리 회전(Yaw)

## 진행 상황
| 항목 | 상태 |
|---|---|
| 구동계(모터·ESC·배터리) | 구매 완료 |
| PCB `v4_opt` | 설계 완료(DRC 오류 0), 실측 확인 후 주문 예정 |
| 프레임 | 3D 모델 작성, 출력 전 |
| 펌웨어 | 미착수 |

## 하드웨어 구성
| 구분 | 부품 |
|---|---|
| MCU | AT128A-70B V2.0 모듈(ATmega128A, 16MHz, 5V), 학교 대여 |
| 모터 | MT2204 2300KV ×4 (CW 2, CCW 2) |
| ESC | FVT LittleBee-Spring 20A(BLHeli_S) ×4, 1–2ms PWM 입력 |
| 배터리 | 3S 1300mAh 90C, XT60 |
| 로직 전원 | MP1584 강압 모듈(3S → 5V), ESC에 BEC가 없어서 사용 |
| 자세 센서 | MPU-6050(GY-521), I²C |
| 고도 센서 | HC-SR04 |
| 통신 | HC-06(블루투스 SPP), 예비로 AR-UART2USB(CP2102) |
| 배터리 전압 | 분압 후 ADC0(PF0)에서 측정 |

모터 전류는 PCB를 지나지 않습니다. 배터리 전원은 XT60 → 분배 하네스 → ESC로 바로 가고, PCB는 로직 전원만 받습니다.

### 핀 할당
| 신호 | 핀 |
|---|---|
| M1 / M2 / M3 / M4 (ESC PWM) | PE5(OC3C) / PB5(OC1A) / PB6(OC1B) / PB7(OC1C) |
| MPU-6050 SCL / SDA / INT | PD0 / PD1 / PE4(INT4) |
| HC-SR04 TRIG / ECHO | PE7 / PE6(INT6) |
| HC-06 RX / TX | PD3(TXD1, 분압해서 3.3V) / PD2(RXD1) |
| 배터리 전압 | PF0(ADC0) |

PF4–PF7(JTAG), PE0/PE1·PB1(ISP)은 쓰지 않습니다.

## PCB (`BLDC/v4_opt/`)
64 × 80mm, 2층, 두께 0.8mm. 손으로 납땜하기 쉽게 스루홀 부품으로 설계했습니다. MCU 모듈은 납땜하지 않고 암헤더(8.5mm)에 꽂아 뗄 수 있습니다.

| 회로도 | PCB 3D |
|---|---|
| ![회로도](BLDC/v4_opt/images/schematic.png) | ![PCB 3D](BLDC/v4_opt/images/3d_iso.png) |

- KiCad 프로젝트: `BLDC/v4_opt/drone_v4_opt.kicad_pro`
- 회로도 PDF: [`drone_v4_opt_schematic.pdf`](BLDC/v4_opt/drone_v4_opt_schematic.pdf)
- 거버(주문용): [`drone_v4_opt_gerber.zip`](BLDC/v4_opt/drone_v4_opt_gerber.zip)
- 설계 문서: [설계·검증](BLDC/v4_opt/MD/design_v4_opt.md), [부품·가격](BLDC/v4_opt/MD/parts_v4_opt.md), [외부 배선·전원 분배](BLDC/v4_opt/MD/wiring_power_v4_opt.md), [주문 전 현황](BLDC/v4_opt/MD/status_v4_opt.md)

## 프레임 (`frame/`)
| 파일 | 내용 |
|---|---|
| `Drone_frame_v4_opt.stl` | PCB `v4_opt`에 맞춘 프레임 |
| `Drone_frame_v4_opt_P1S_plate.stl` | Bambu Lab P1S 출력판 배치용 |
| `Leg.stl`, `Batt. stopper.stl` | 다리, 배터리 스토퍼 |
| `Drone_frame.step` | 수정용 STEP |

## 조종 방식
- 노트북과 HC-06을 페어링한 뒤, 블루투스 COM 포트를 Tera Term으로 엽니다(9600 또는 19200bps).
- Tera Term은 키를 눌렀다는 정보만 보내므로(뗐다는 정보 없음) 키를 한 번 누를 때마다 스로틀 등을 한 단계씩 올리거나 내립니다. 긴급 정지 키는 따로 둡니다.
- 페일세이프: Tera Term 매크로로 생존 신호를 주기적으로 보내고, 신호가 끊기면 기체가 스스로 멈춥니다.

## 개발 환경
- 펌웨어: AVR Studio 4.19 + WinAVR-20100110, USB JTAG ICE(mkII 호환)
- PCB: KiCad
- 프레임: Fusion 360, 학교 3D 프린터로 출력

## 저장소 구성
| 경로 | 내용 |
|---|---|
| `BLDC/v4_opt/` | 최종 PCB(KiCad, 거버, 이미지, 설계 문서) |
| `frame/` | 프레임 STL·STEP, 미리보기 이미지 |
| `datasheet/` | MCU 모듈, USB-UART 모듈 매뉴얼 |
| `BLHeli_S-manual-SiLabs-Rev16.x.pdf` | ESC 펌웨어 매뉴얼 |
| `CLAUDE.md` | 설계 결정·제약 상세 기록 |
