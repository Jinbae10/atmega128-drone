/* 통합 비행 펌웨어 초안 (PCB v4_opt 핀 기준)
 *
 * 핀: M1=PE5(OC3C), M2/M3/M4=PB5/PB6/PB7(OC1A/B/C), SCL/SDA=PD0/PD1(MPU-6050),
 *     VBAT=PF0(ADC0), RXD1/TXD1=PD2/PD3(HC-06 또는 AR-UART2USB). 초음파(HC-SR04)는 아직 안 씀
 *
 * 구조: Timer1 오버플로(400Hz)마다 한 번 도는 제어 루프
 *   명령 수신 → IMU 읽기 → 상보 필터 → PID → 모터 믹싱 → ESC 출력
 *   그 사이사이에 배터리·텔레메트리(200ms)
 *
 * 키: r 아밍 / x·스페이스 긴급 정지 / w,s 스로틀 ± / i,k 앞·뒤 1° / a,d 왼·오른쪽 1° / j,l Yaw 좌·우
 *     c 회전만 멈춤 / 0 기울기 목표 0으로 (기울기 목표는 x·r 뒤에도 유지) / 1,2 Kp ±0.5 / 3,4 Ki ±0.1 / 5,6 Kd ±0.1 / 7,8 Yaw Kp ±0.5 / 9 필터 0.995↔0.998 / p 게인 출력
 *     (게인 키를 누르면 현재 게인을 바로 출력)
 *     아무 문자나 생존 신호 ('.'를 Tera Term 매크로로 100ms마다 송신)
 *
 * 부호 규칙: roll+ = 오른쪽이 내려감, pitch+ = 기수가 내려감, yaw+ = 위에서 봐서 반시계.
 * GY-521 축(2026-12-12 hw_test 실측): 센서 +X = 기체 왼쪽, +Y = 뒤, +Z = 위
 *   기수 숙임 → Ay+, Gx+ / 오른쪽 내림 → Ax+  ⇒ roll = Ax·(-Gy), pitch = Ay·Gx, yaw = Gz
 */
#define F_CPU 16000000UL
#include <avr/io.h>
#include <avr/interrupt.h>
#include <util/delay.h>
#include <stdint.h>
#include <stdio.h>
#include <math.h>

/* ---------- 조정값 ---------- */
#define UBRR_VAL      103       /* 9600 (HC-06 기본). 19200은 51 */
#define LOOP_HZ       400
#define DT            (1.0f / LOOP_HZ)
#define ESC_TOP       4999      /* 0.5us 단위, 2.5ms = 400Hz. ESC가 못 받으면 39999(50Hz)로 */
#define THR_MIN       1000      /* 정지 (부팅 직후 이 값 유지 → BLHeli 캘리브레이션 진입 방지) */
#define THR_IDLE      1100      /* 아밍 후 공회전 */
#define THR_MAX       1700      /* 호버 1500~1520(2026-12-15) + 여유 약 200 */
#define MOTOR_MAX     2000
#define THR_STEP      20
#define ANGLE_STEP    1.0f      /* i/k/a/d 1회당 목표 기울기 (도) */
#define ANGLE_LIM     15.0f
#define TILT_CUT      45.0f     /* 이보다 기울면 정지 (뒤집힘) */
#define I_THR         1400      /* 이 스로틀 미만에서는 적분을 쌓지 않음 (이륙 전 누적 방지). 호버 T를 재면 그보다 조금 낮게 */
#define YAW_STEP      30.0f     /* j/l 1회당 목표 회전율 (도/s) */
#define I_OUT_LIM     200.0f    /* 적분항 출력 상한 (us). 예전 I_LIM 20도·s는 Ki 0.2에서 4us뿐이라 오차를 못 없앰 */
#define ALIVE_TIMEOUT (LOOP_HZ / 2)  /* 500ms */
#define CF_A          0.998f    /* 상보 필터: 자이로 비중 (시정수 약 1.25s). 12-15 끈 비행에서 0.995보다 원을 그리는 흐름이 작았음 */
#define CF_B          0.995f    /* 9 키로 되돌려 비교하는 이전 값 (시정수 약 0.5s) */
#define ACC_LPF       0.1f      /* 가속도 저역 통과 (400Hz에서 약 6Hz). 프롭 진동이 atan에 들어가 각도가 0 쪽으로 줄어드는 것 방지 */
#define ROLL_TRIM     -0.4f     /* 수평 보정 (도). 2026-12-15 수평계 -3.4에 끈 비행에서 맞춘 목표 r+3을 더함. 책상 수평에서는 R이 약 -25로 보임 */
#define PITCH_TRIM    -1.5f     /* 같은 방법: 0.5에 p-2를 더함. 책상 수평에서는 P가 약 +19로 보임. GY-521을 다시 끼우면 둘 다 다시 잴 것 */
#define VBAT_CAL      3.483f    /* 분압비. 설계 3.0, 실측 보정 3.483 (J1 12.0V → 10337mV 표시, 2026-12-02). hw_test와 같게 */
#define VBAT_LOW_MV   10500     /* 3S 셀당 3.5V */
#define RAD2DEG       57.29578f

/* ---------- 타이머 ---------- */
volatile uint8_t loop_flag;

ISR(TIMER1_OVF_vect)
{
    loop_flag = 1;
}

/* ---------- USART1 (송수신 모두 인터럽트 버퍼: printf가 제어 루프를 막지 않게) ---------- */
#define RXB 16
#define TXB 128
volatile uint8_t rx_buf[RXB], rx_head, rx_tail;
volatile uint8_t tx_buf[TXB], tx_head, tx_tail;

ISR(USART1_RX_vect)
{
    uint8_t c = UDR1;
    uint8_t n = (rx_head + 1) & (RXB - 1);
    if (n != rx_tail) {
        rx_buf[rx_head] = c;
        rx_head = n;
    }
}

ISR(USART1_UDRE_vect)
{
    if (tx_head == tx_tail) {
        UCSR1B &= ~(1 << UDRIE1);
    } else {
        UDR1 = tx_buf[tx_tail];
        tx_tail = (tx_tail + 1) & (TXB - 1);
    }
}

static int uart_putchar(char c, FILE *f)
{
    uint8_t n = (tx_head + 1) & (TXB - 1);
    (void)f;
    if (n == tx_tail)
        return 0;               /* 버퍼가 차면 버림 (텔레메트리 손실 < 루프 지연) */
    tx_buf[tx_head] = c;
    tx_head = n;
    UCSR1B |= (1 << UDRIE1);
    return 0;
}

static int uart_getc(void)
{
    uint8_t c;
    if (rx_head == rx_tail)
        return -1;
    c = rx_buf[rx_tail];
    rx_tail = (rx_tail + 1) & (RXB - 1);
    return c;
}

/* ---------- TWI / MPU-6050 ---------- */
#define MPU_W 0xD0
#define MPU_R 0xD1

static uint8_t twi_wait(void)
{
    uint16_t n = 2000;          /* 약 1ms 타임아웃: 선이 빠져도 루프가 멈추지 않게 */
    while (!(TWCR & (1 << TWINT)))
        if (--n == 0)
            return 0;
    return 1;
}

static uint8_t twi_start(uint8_t sla)
{
    TWCR = (1 << TWINT) | (1 << TWSTA) | (1 << TWEN);
    if (!twi_wait())
        return 0;
    TWDR = sla;
    TWCR = (1 << TWINT) | (1 << TWEN);
    if (!twi_wait())
        return 0;
    return (TWSR & 0xF8) == ((sla & 1) ? 0x40 : 0x18);   /* SLA ACK */
}

static uint8_t twi_write(uint8_t d)
{
    TWDR = d;
    TWCR = (1 << TWINT) | (1 << TWEN);
    return twi_wait();
}

static void twi_stop(void)
{
    TWCR = (1 << TWINT) | (1 << TWSTO) | (1 << TWEN);
}

static uint8_t mpu_write(uint8_t reg, uint8_t val)
{
    uint8_t ok = twi_start(MPU_W) && twi_write(reg) && twi_write(val);
    twi_stop();
    return ok;
}

static uint8_t mpu_read(uint8_t reg, uint8_t *buf, uint8_t len)
{
    uint8_t i;
    if (!(twi_start(MPU_W) && twi_write(reg) && twi_start(MPU_R))) {
        twi_stop();
        return 0;
    }
    for (i = 0; i < len; i++) {
        TWCR = (1 << TWINT) | (1 << TWEN) | (i < len - 1 ? (1 << TWEA) : 0);
        if (!twi_wait()) {
            twi_stop();
            return 0;
        }
        buf[i] = TWDR;
    }
    twi_stop();
    return 1;
}

static uint8_t mpu_init(void)
{
    return mpu_write(0x6B, 0x01)     /* PWR_MGMT_1: 슬립 해제, X 자이로 PLL 클럭 */
        && mpu_write(0x1A, 0x03)     /* CONFIG: DLPF 약 44Hz (모터 진동 감쇠) */
        && mpu_write(0x1B, 0x08)     /* GYRO ±500dps → 65.5 LSB/(도/s) */
        && mpu_write(0x1C, 0x10);    /* ACCEL ±8g */
}

/* buf[14]: ACCEL XYZ, TEMP, GYRO XYZ (빅 엔디언) */
#define RAW(i) ((int16_t)((buf[(i) * 2] << 8) | buf[(i) * 2 + 1]))

/* ---------- ESC ---------- */
static void esc_init(void)
{
    ICR1 = ESC_TOP;
    ICR3 = ESC_TOP;
    TCCR1A = (1 << COM1A1) | (1 << COM1B1) | (1 << COM1C1) | (1 << WGM11);  /* 모드 14 Fast PWM, TOP=ICR */
    TCCR1B = (1 << WGM13) | (1 << WGM12) | (1 << CS11);                     /* 분주 8 → 0.5us */
    TCCR3A = (1 << COM3C1) | (1 << WGM31);
    TCCR3B = (1 << WGM33) | (1 << WGM32) | (1 << CS31);
    OCR1A = OCR1B = OCR1C = OCR3C = THR_MIN * 2;
    DDRB |= (1 << PB5) | (1 << PB6) | (1 << PB7);
    DDRE |= (1 << PE5);
    TIMSK |= (1 << TOIE1);
}

/* 위치 → 모터 번호 대응. ponytail: 프레임에 달고 나서 M1~M4 위치에 맞게 이 네 줄만 바꾼다 */
static void esc_write(int16_t fl, int16_t fr, int16_t rr, int16_t rl)
{
    OCR3C = fl * 2;     /* M1 */
    OCR1A = fr * 2;     /* M2 */
    OCR1B = rr * 2;     /* M3 */
    OCR1C = rl * 2;     /* M4 */
}

static int16_t clamp_i(int16_t v, int16_t lo, int16_t hi)
{
    return v < lo ? lo : (v > hi ? hi : v);
}

static float clamp_f(float v, float lim)
{
    return v < -lim ? -lim : (v > lim ? lim : v);
}

int main(void)
{
    uint8_t buf[14];
    float gbx = 0, gby = 0, gbz = 0;
    float fax = 0, fay = 0, faz = 4096;     /* 필터한 가속도 (±8g: 4096 LSB/g) */
    uint8_t show;
    float roll = 0, pitch = 0, rate_r, rate_p, rate_y, acc_r, acc_p;
    float i_r = 0, i_p = 0, e, out_r = 0, out_p = 0, out_y = 0;
    float kp = 11.5f, ki = 0.8f, kd = 1.0f, kp_y = 1.0f;   /* 단위: us/도, us/(도·s), us/(도/s). 2026-12-12 지그 값, Ki는 12-15 끈 비행 값 */
    float cf = CF_A;                /* 상보 필터 자이로 비중. 9 키로 전환 */
    float ilim;
    float tgt_r = 0, tgt_p = 0, tgt_y = 0;
    int16_t thr = THR_MIN;
    uint8_t armed = 0;
    uint16_t alive = 0, n = 0, overrun = 0, imu_err = 0;
    uint16_t vbat_mv = 0;
    long sx = 0, sy = 0, sz = 0;
    int c;

    esc_init();                         /* 가장 먼저: ESC에 1000us 고정 */

    UBRR1H = 0;
    UBRR1L = UBRR_VAL;
    UCSR1B = (1 << TXEN1) | (1 << RXEN1) | (1 << RXCIE1);
    UCSR1C = (1 << UCSZ11) | (1 << UCSZ10);
    fdevopen(uart_putchar, 0);

    ADMUX = (1 << REFS0);               /* AVCC 기준, ADC0 */
    ADCSRA = (1 << ADEN) | (1 << ADPS2) | (1 << ADPS1) | (1 << ADPS0);

    TWSR = 0;
    TWBR = 12;                          /* 400kHz */

    sei();
    _delay_ms(100);
    printf("flight v0\n\r");

    if (!mpu_init()) {
        printf("MPU FAIL\n\r");
        while (1);                      /* 모터는 1000us 유지 */
    }

    /* 자이로 영점: 부팅 후 1초 동안 기체를 움직이지 말 것 */
    for (n = 0; n < LOOP_HZ; n++) {
        while (!loop_flag);
        loop_flag = 0;
        if (!mpu_read(0x3B, buf, 14)) {
            n--;
            continue;
        }
        sx += RAW(4);               /* 자이로 X·Y·Z 원시값 영점 */
        sy += RAW(5);
        sz += RAW(6);
    }
    gbx = (float)sx / LOOP_HZ;
    gby = (float)sy / LOOP_HZ;
    gbz = (float)sz / LOOP_HZ;
    printf("ready\n\r");
    n = 0;

    while (1) {
        while (!loop_flag);
        loop_flag = 0;
        n++;

        /* 1. 명령 */
        show = 0;
        while ((c = uart_getc()) >= 0) {
            alive = 0;
            switch (c) {
            case 'r':
                if (!armed) {
                    armed = 1;
                    thr = THR_IDLE;
                    i_r = i_p = 0;
                    tgt_y = 0;          /* 기울기 목표는 유지: 흐름 보정값을 다시 누르지 않게 */
                    printf("ARM\n\r");
                }
                break;
            case 'x':
            case ' ':
                armed = 0;
                printf("STOP\n\r");
                break;
            case 'w': thr += THR_STEP; break;
            case 's': thr -= THR_STEP; break;
            case 'i': tgt_p += ANGLE_STEP; break;   /* 앞으로 = 기수 내림 */
            case 'k': tgt_p -= ANGLE_STEP; break;
            case 'j': tgt_y += YAW_STEP; break;
            case 'l': tgt_y -= YAW_STEP; break;
            case 'a': tgt_r -= ANGLE_STEP; break;   /* 왼쪽 */
            case 'd': tgt_r += ANGLE_STEP; break;   /* 오른쪽 내림 */
            case 'c': tgt_y = 0; break;
            case '0': tgt_r = tgt_p = 0; break;
            case '1': kp -= 0.5f; show = 1; break;
            case '2': kp += 0.5f; show = 1; break;
            case '3': ki -= 0.1f; show = 1; break;
            case '4': ki += 0.1f; show = 1; break;
            case '5': kd -= 0.1f; show = 1; break;
            case '6': kd += 0.1f; show = 1; break;
            case '7': kp_y -= 0.5f; show = 1; break;
            case '8': kp_y += 0.5f; show = 1; break;
            case '9': cf = (cf == CF_A) ? CF_B : CF_A; show = 1; break;
            case 'p': show = 1; break;
            }
        }
        if (kp < 0) kp = 0;
        if (ki < 0) ki = 0;
        if (kd < 0) kd = 0;
        if (kp_y < 0) kp_y = 0;
        if (show)                       /* 게인 키를 누를 때마다 현재 값 출력 */
            printf("Kp%d Ki%d Kd%d Ky%d (x100) CF%d\n\r",
                   (int)(kp * 100), (int)(ki * 100), (int)(kd * 100), (int)(kp_y * 100),
                   (int)(cf * 1000 + 0.5f));
        tgt_p = clamp_f(tgt_p, ANGLE_LIM);
        tgt_r = clamp_f(tgt_r, ANGLE_LIM);
        thr = clamp_i(thr, THR_IDLE, THR_MAX);

        /* 2. 페일세이프. ponytail: 즉시 정지. "서서히 하강"으로 정하면 여기서 thr을 줄여 간다 */
        if (alive < ALIVE_TIMEOUT) {
            alive++;
        } else if (armed) {
            armed = 0;
            printf("FAILSAFE\n\r");
        }

        /* 3. IMU → 상보 필터 */
        if (!mpu_read(0x3B, buf, 14)) {
            imu_err++;
            armed = 0;                  /* 자세를 모르면 띄울 수 없다 */
            esc_write(THR_MIN, THR_MIN, THR_MIN, THR_MIN);
            continue;
        }
        /* 센서 축 → 기체 축 (위 주석의 실측 대응) */
        rate_r = -(RAW(5) - gby) / 65.5f;   /* -Gy */
        rate_p =  (RAW(4) - gbx) / 65.5f;   /*  Gx */
        rate_y =  (RAW(6) - gbz) / 65.5f;   /*  Gz */
        fax += (RAW(0) - fax) * ACC_LPF;
        fay += (RAW(1) - fay) * ACC_LPF;
        faz += (RAW(2) - faz) * ACC_LPF;
        acc_r = atan2(fax, faz) * RAD2DEG;                              /* Ax */
        acc_p = atan2(fay, sqrt(fax * fax + faz * faz)) * RAD2DEG;      /* Ay */
        roll = cf * (roll + rate_r * DT) + (1 - cf) * (acc_r - ROLL_TRIM);
        pitch = cf * (pitch + rate_p * DT) + (1 - cf) * (acc_p - PITCH_TRIM);

        if (armed && (fabs(roll) > TILT_CUT || fabs(pitch) > TILT_CUT)) {
            armed = 0;
            printf("TILT\n\r");
        }

        /* 4. PID (각도 P·I, D는 자이로 회전율) → 5. X형 믹싱 */
        if (armed) {
            e = tgt_r - roll;
            ilim = I_OUT_LIM / (ki > 0.01f ? ki : 0.01f);   /* ki·i가 I_OUT_LIM을 넘지 않게 */
            if (thr >= I_THR)
                i_r += e * DT;
            i_r = clamp_f(i_r, ilim);
            out_r = kp * e + ki * i_r - kd * rate_r;

            e = tgt_p - pitch;
            if (thr >= I_THR)
                i_p += e * DT;
            i_p = clamp_f(i_p, ilim);
            out_p = kp * e + ki * i_p - kd * rate_p;

            out_y = kp_y * (tgt_y - rate_y);

            if (thr < THR_IDLE + 50)    /* 바닥에 있을 때 적분 누적 방지 */
                i_r = i_p = 0;

            /* 프롭 방향(위에서 봄): M1 앞왼·M3 뒤오 CCW, M2 앞오·M4 뒤왼 CW.
             * yaw+(반시계)는 CW 쌍을 빠르게 → 반작용 토크로 기체가 반시계로 돈다 */
            esc_write(clamp_i(thr + out_r - out_p - out_y, THR_IDLE, MOTOR_MAX),   /* M1 앞왼 CCW */
                      clamp_i(thr - out_r - out_p + out_y, THR_IDLE, MOTOR_MAX),   /* M2 앞오 CW */
                      clamp_i(thr - out_r + out_p - out_y, THR_IDLE, MOTOR_MAX),   /* M3 뒤오 CCW */
                      clamp_i(thr + out_r + out_p + out_y, THR_IDLE, MOTOR_MAX));  /* M4 뒤왼 CW */
        } else {
            thr = THR_MIN;
            esc_write(THR_MIN, THR_MIN, THR_MIN, THR_MIN);
        }

        /* 6. 배터리·텔레메트리 (200ms) */
        if (n % (LOOP_HZ / 5) == 0) {
            ADCSRA |= (1 << ADSC);
            while (ADCSRA & (1 << ADSC));
            vbat_mv = ADC * (5000.0f * VBAT_CAL / 1023);
            printf("R%d P%d T%d V%u O%u E%u r%+d p%+d%s\n\r",
                   (int)(roll * 10), (int)(pitch * 10), thr, vbat_mv,
                   overrun, imu_err, (int)tgt_r, (int)tgt_p,     /* r·p: 기울기 목표 (도) */
                   (vbat_mv > 5000 && vbat_mv < VBAT_LOW_MV) ? " LOWBAT" : "");
        }

        if (loop_flag)                  /* 2.5ms 안에 못 끝냄 → 고정소수점 전환 검토 */
            overrun++;
    }
}
