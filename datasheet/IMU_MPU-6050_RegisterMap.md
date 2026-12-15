# MPU-6050 레지스터 맵 (GY-521 탑재 칩)

> 출처: `IMU_MPU-6050_RegisterMap.pdf` — InvenSense RM-MPU-6000A-00 Rev 3.2 (2011-11-14), "MPU-6000 and MPU-6050 Register Map and Descriptions"
> 이 문서는 **레지스터 맵**만 다룬다. 전기적 특성·온도 환산식·self-test 한계값·GY-521 보드 회로(AD0, 레귤레이터, 풀업)는 [IMU_MPU-6050_Datasheet.md](IMU_MPU-6050_Datasheet.md) (`IMU_MPU-6050_Datasheet.pdf`)를 참조.
> 드론 펌웨어(I²C, 자세 추정, DATA_RDY 인터럽트)에 필요한 레지스터만 정리. 생략: 보조 I²C 마스터(Reg 36–54, 73–103), 모션/자유낙하 검출(Reg 29–34, 97, 105), FIFO(Reg 35, 114–116).

## 1. 기본 사항
| 항목 | 내용 |
|---|---|
| 인터페이스 | MPU-6050은 I²C만, 최대 400kHz (SPI는 MPU-6000 전용) |
| I²C 주소 | 7비트 `0b110100x`, x = AD0 핀. AD0=0 → **0x68**, AD0=1 → 0x69 |
| 전원 인가 시 | **슬립 모드로 시작** → PWR_MGMT_1의 SLEEP을 0으로 써야 측정 시작 |
| 리셋값 | 전부 0x00, 단 PWR_MGMT_1(0x6B) = **0x40**(SLEEP=1), WHO_AM_I(0x75) = **0x68** |
| 데이터 형식 | 16비트 2의 보수, `_H`가 상위 바이트, `_L`이 하위 바이트 |
| 버스트 읽기 | 직렬 인터페이스가 쉬는 동안만 사용자용 레지스터가 갱신되므로, 0x3B부터 연속 읽기하면 같은 샘플 시점의 값이 보장된다. 단일 바이트로 나눠 읽으면 DATA_RDY로 시점을 맞춰야 한다 |

## 2. 사용 레지스터 요약
| Hex | Dec | 이름 | R/W | Bit7 | Bit6 | Bit5 | Bit4 | Bit3 | Bit2 | Bit1 | Bit0 |
|---|---|---|---|---|---|---|---|---|---|---|---|
| 19 | 25 | SMPLRT_DIV | R/W | SMPLRT_DIV[7:0] |||||||
| 1A | 26 | CONFIG | R/W | - | - | EXT_SYNC_SET[2:0] ||| DLPF_CFG[2:0] |||
| 1B | 27 | GYRO_CONFIG | R/W | XG_ST | YG_ST | ZG_ST | FS_SEL[1:0] || - | - | - |
| 1C | 28 | ACCEL_CONFIG | R/W | XA_ST | YA_ST | ZA_ST | AFS_SEL[1:0] || ACCEL_HPF[2:0] |||
| 37 | 55 | INT_PIN_CFG | R/W | INT_LEVEL | INT_OPEN | LATCH_INT_EN | INT_RD_CLEAR | FSYNC_INT_LEVEL | FSYNC_INT_EN | I2C_BYPASS_EN | CLKOUT_EN |
| 38 | 56 | INT_ENABLE | R/W | FF_EN | MOT_EN | ZMOT_EN | FIFO_OFLOW_EN | I2C_MST_INT_EN | - | - | DATA_RDY_EN |
| 3A | 58 | INT_STATUS | R | FF_INT | MOT_INT | ZMOT_INT | FIFO_OFLOW_INT | I2C_MST_INT | - | - | DATA_RDY_INT |
| 3B–40 | 59–64 | ACCEL_X/Y/ZOUT_H/L | R | 가속도 X, Y, Z (각 H·L) ||||||||
| 41–42 | 65–66 | TEMP_OUT_H/L | R | 온도 ||||||||
| 43–48 | 67–72 | GYRO_X/Y/ZOUT_H/L | R | 자이로 X, Y, Z (각 H·L) ||||||||
| 68 | 104 | SIGNAL_PATH_RESET | W | - | - | - | - | - | GYRO_RESET | ACCEL_RESET | TEMP_RESET |
| 6A | 106 | USER_CTRL | R/W | - | FIFO_EN | I2C_MST_EN | I2C_IF_DIS | - | FIFO_RESET | I2C_MST_RESET | SIG_COND_RESET |
| 6B | 107 | PWR_MGMT_1 | R/W | DEVICE_RESET | SLEEP | CYCLE | - | TEMP_DIS | CLKSEL[2:0] |||
| 6C | 108 | PWR_MGMT_2 | R/W | LP_WAKE_CTRL[1:0] || STBY_XA | STBY_YA | STBY_ZA | STBY_XG | STBY_YG | STBY_ZG |
| 75 | 117 | WHO_AM_I | R | - | WHO_AM_I[6:1] ||||||  - |

## 3. 레지스터 상세

### 3.1 SMPLRT_DIV (0x19) — 샘플레이트 분주
```
Sample Rate = 자이로 출력 레이트 / (1 + SMPLRT_DIV)
자이로 출력 레이트 = 8kHz (DLPF_CFG = 0 또는 7), 1kHz (DLPF_CFG = 1~6)
```
- 센서 레지스터, FIFO, DATA_RDY 인터럽트가 모두 이 Sample Rate로 갱신된다.
- 가속도 출력은 1kHz 고정 → Sample Rate가 1kHz보다 크면 같은 가속도 값이 반복된다.

### 3.2 CONFIG (0x1A) — DLPF·FSYNC
EXT_SYNC_SET: FSYNC 핀 샘플링 위치. **0 = 입력 비활성**(GY-521에서는 0 사용).

| DLPF_CFG | 가속 대역폭(Hz) | 가속 지연(ms) | 자이로 대역폭(Hz) | 자이로 지연(ms) | 자이로 Fs(kHz) |
|---|---|---|---|---|---|
| 0 | 260 | 0 | 256 | 0.98 | 8 |
| 1 | 184 | 2.0 | 188 | 1.9 | 1 |
| 2 | 94 | 3.0 | 98 | 2.8 | 1 |
| 3 | 44 | 4.9 | 42 | 4.8 | 1 |
| 4 | 21 | 8.5 | 20 | 8.3 | 1 |
| 5 | 10 | 13.8 | 10 | 13.4 | 1 |
| 6 | 5 | 19.0 | 5 | 18.6 | 1 |
| 7 | 예약 | | 예약 | | 8 |

가속도 Fs는 1kHz. 대역폭을 낮추면 모터 진동이 줄지만 지연이 늘어 PID 위상 여유가 줄어든다.

### 3.3 GYRO_CONFIG (0x1B) — 자이로 범위·self-test
| FS_SEL | 범위 | 감도 |
|---|---|---|
| 0 | ±250 °/s | 131 LSB/(°/s) |
| 1 | ±500 °/s | 65.5 LSB/(°/s) |
| 2 | ±1000 °/s | 32.8 LSB/(°/s) |
| 3 | ±2000 °/s | 16.4 LSB/(°/s) |

- XG_ST/YG_ST/ZG_ST = 1: 해당 축 self-test. 응답 = (self-test 켠 출력) − (끈 출력), 한계값은 Product Specification.
- Bit2–0 예약.

### 3.4 ACCEL_CONFIG (0x1C) — 가속도 범위·HPF
| AFS_SEL | 범위 | 감도 |
|---|---|---|
| 0 | ±2g | 16384 LSB/g |
| 1 | ±4g | 8192 LSB/g |
| 2 | ±8g | 4096 LSB/g |
| 3 | ±16g | 2048 LSB/g |

> 원문 표는 단위를 "LSB/mg"로 적었으나 값으로 보아 LSB/g가 맞다.

- XA_ST/YA_ST/ZA_ST = 1: 해당 축 self-test.
- ACCEL_HPF: 모션 검출기 경로 전용 고역 필터. **데이터 레지스터 출력에는 적용되지 않는다** (0 = Reset/비활성, 1–4 = 5/2.5/1.25/0.63Hz, 7 = Hold).

### 3.5 INT_PIN_CFG (0x37) — INT 핀 동작
| 비트 | 0 | 1 |
|---|---|---|
| INT_LEVEL (7) | 액티브 하이 | 액티브 로우 |
| INT_OPEN (6) | 푸시풀 | 오픈 드레인 |
| LATCH_INT_EN (5) | 50µs 펄스 | 인터럽트 클리어까지 유지 |
| INT_RD_CLEAR (4) | INT_STATUS 읽을 때만 클리어 | 아무 레지스터나 읽으면 클리어 |
| FSYNC_INT_LEVEL (3) | FSYNC 액티브 하이 | 액티브 로우 |
| FSYNC_INT_EN (2) | FSYNC 인터럽트 끔 | 켬 |
| I2C_BYPASS_EN (1) | 보조 I²C 접근 불가 | I2C_MST_EN=0일 때 호스트가 보조 I²C(AUX_DA/CL)에 직접 접근 |
| CLKOUT_EN (0) | 끔 | CLKOUT 핀에 기준 클럭 출력 |

### 3.6 INT_ENABLE (0x38) / INT_STATUS (0x3A)
- 각 비트 1 = 해당 소스 인터럽트 허용(INT_ENABLE) / 발생(INT_STATUS). Bit2–1 예약.
- **DATA_RDY_EN**: 모든 센서 레지스터 쓰기가 끝날 때마다 인터럽트.
- INT_STATUS는 **읽으면 클리어**된다.

### 3.7 측정 레지스터 (0x3B–0x48)
| Hex | 이름 | Hex | 이름 |
|---|---|---|---|
| 3B | ACCEL_XOUT_H | 3C | ACCEL_XOUT_L |
| 3D | ACCEL_YOUT_H | 3E | ACCEL_YOUT_L |
| 3F | ACCEL_ZOUT_H | 40 | ACCEL_ZOUT_L |
| 41 | TEMP_OUT_H | 42 | TEMP_OUT_L |
| 43 | GYRO_XOUT_H | 44 | GYRO_XOUT_L |
| 45 | GYRO_YOUT_H | 46 | GYRO_YOUT_L |
| 47 | GYRO_ZOUT_H | 48 | GYRO_ZOUT_L |

- 0x3B부터 **14바이트 버스트 읽기**로 가속 3축·온도·자이로 3축을 한 번에 읽는다.
- 값은 Sample Rate(0x19)마다 갱신, 16비트 2의 보수.
- 온도 환산 계수·오프셋은 이 문서에 없음(Product Specification 6.4절).

### 3.8 SIGNAL_PATH_RESET (0x68) — 쓰기 전용
GYRO_RESET/ACCEL_RESET/TEMP_RESET = 1: 해당 센서의 ADC·필터를 전원 인가 상태로 되돌린다. **센서 레지스터 값은 지우지 않는다.** Bit7–3 예약.

### 3.9 USER_CTRL (0x6A)
| 비트 | 기능 |
|---|---|
| FIFO_EN (6) | 1 = FIFO 사용 |
| I2C_MST_EN (5) | 1 = 보조 I²C 마스터 모드. 0 = AUX 라인이 주 I²C에 논리적으로 연결(바이패스 전제조건) |
| I2C_IF_DIS (4) | **MPU-6050은 항상 0** |
| FIFO_RESET (2) | FIFO_EN=0일 때 1 → FIFO 리셋, 자동 0 |
| I2C_MST_RESET (1) | I2C_MST_EN=0일 때 1 → I²C 마스터 리셋, 자동 0 |
| SIG_COND_RESET (0) | 1 → 모든 센서 신호 경로 리셋 + **센서 레지스터도 지움**, 자동 0 |

### 3.10 PWR_MGMT_1 (0x6B) — 전원·클럭 (리셋값 0x40)
| 비트 | 기능 |
|---|---|
| DEVICE_RESET (7) | 1 → 모든 레지스터 기본값으로 리셋, 완료 후 자동 0 |
| SLEEP (6) | 1 = 슬립. **전원 인가 시 1** |
| CYCLE (5) | SLEEP=0에서 1 → 슬립/1회 샘플 반복(주기는 LP_WAKE_CTRL) |
| TEMP_DIS (3) | 1 = 온도 센서 끔 |
| CLKSEL[2:0] | 클럭 소스(아래 표) |

| CLKSEL | 클럭 소스 |
|---|---|
| 0 | 내부 8MHz 오실레이터 (전원 인가 기본값) |
| 1 | PLL, X축 자이로 기준 |
| 2 | PLL, Y축 자이로 기준 |
| 3 | PLL, Z축 자이로 기준 |
| 4 | PLL, 외부 32.768kHz |
| 5 | PLL, 외부 19.2MHz |
| 6 | 예약 |
| 7 | 클럭 정지, 타이밍 발생기 리셋 유지 |

데이터시트는 안정성을 위해 **자이로 기준(1–3) 또는 외부 클럭** 사용을 강력히 권장한다.

### 3.11 PWR_MGMT_2 (0x6C)
- STBY_xA / STBY_xG = 1: 해당 축 가속도/자이로 대기 모드. 클럭 기준으로 쓰는 자이로 축을 대기시키면 클럭이 내부 8MHz로 자동 전환된다.
- LP_WAKE_CTRL: 가속도 전용 저전력 모드 깨어남 주기(0 = 1.25Hz, 1 = 2.5Hz, 2 = 5Hz, 3 = 10Hz). 드론에서는 사용하지 않음(0x00 유지).

### 3.12 WHO_AM_I (0x75) — 장치 확인
- 7비트 I²C 주소의 상위 6비트(Bit6–1 = `110100`). **AD0 핀 상태와 무관하게 0x68**을 읽는다. Bit7·Bit0은 0 고정.
- 통신 확인용: 0x68이 아니면 배선·주소 문제.

## 4. 초기화 순서 (위 레지스터 기준 예시)
| 순서 | 레지스터 | 값 | 의미 |
|---|---|---|---|
| 1 | WHO_AM_I (0x75) 읽기 | 0x68 확인 | 통신 확인 |
| 2 | PWR_MGMT_1 (0x6B) | 0x01 | 슬립 해제, X축 자이로 PLL 클럭 |
| 3 | SMPLRT_DIV (0x19) | 0x01 | 1kHz / 2 = 500Hz (DLPF 사용 시) |
| 4 | CONFIG (0x1A) | 0x03 | DLPF 44/42Hz, FSYNC 끔 |
| 5 | GYRO_CONFIG (0x1B) | 0x08 | ±500 °/s (65.5 LSB/(°/s)) |
| 6 | ACCEL_CONFIG (0x1C) | 0x08 | ±4g (8192 LSB/g) |
| 7 | INT_PIN_CFG (0x37) | 0x00 또는 0x10 | 액티브 하이, 푸시풀, 50µs 펄스 (0x10이면 아무 읽기로 클리어) |
| 8 | INT_ENABLE (0x38) | 0x01 | DATA_RDY 인터럽트 → PE4(INT4) (v4_opt 기준, v4는 PE6) |

샘플레이트·DLPF·범위 값은 제어 주기와 진동 시험 후 조정할 출발값이다(문서 권장값 아님).
