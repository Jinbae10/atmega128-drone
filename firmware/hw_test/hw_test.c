/* 하드웨어 통합 시험 (PCB v4_opt 핀): 블루투스·자이로·배터리 전압·ESC PWM을 한 프로그램으로 (초음파 제외)
 * USART1 9600 8N1 (HC-06) → Tera Term
 * 핀: VBAT_SENSE=PF0/ADC0(우 1), RXD1/TXD1=PD2/PD3, SCL/SDA=PD0/PD1, IMU_INT=PE4/INT4,
 *     M1=PE5/OC3C, M2/M3/M4=PB5/PB6/PB7=OC1A/B/C
 * 전원: 3S LiPo (XT60 → ESC 4개 + J1). 배터리를 꽂으면 MCU와 ESC가 함께 켜진다
 *
 * 화면: b 블루투스(1초마다 alive)  i 자이로(0.2초)  v 배터리 전압(1초)  h 도움말
 * PWM (어느 화면에서나): 1~4 모터 선택, 0 전체, w +50us, s -50us, x·스페이스 전체 정지
 * 그 밖의 키는 echo로 돌려보냄 (블루투스 수신 확인)
 *
 * 정상: alive 증가·echo 응답 / WHO_AM_I 0x68, 수평 Az≈+1000mg, 정지 G≈0, INT≈100Hz /
 *       VBAT ≈ 배터리 전압(만충 12.6V, 10.5V 미만이면 충전) / ESC 아밍음(3비프 → 저음 → 고음) 후 w로 회전
 * !! 프롭 제거. 부팅 직후 ESC 전부 1000us(아밍), 상한 1300us. 통신 끊김 페일세이프 없음 !!
 */
#define F_CPU 16000000UL
#include <avr/io.h>
#include <avr/interrupt.h>
#include <util/delay.h>
#include <stdio.h>

#define UBRR_VAL 103            /* 9600 (HC-06 기본). 유선 19200은 51 */
#define ESC_TOP  39999          /* 0.5us 단위, 20ms = 50Hz. Timer1 오버플로가 20ms 시간 기준 */
#define THR_MIN  1000
#define THR_MAX  1300           /* ponytail: 시험 상한. 전류 측정 때만 올린다 */
#define THR_STEP 50
#define VBAT_CAL 3483           /* 분압비 ×1000. 설계 3.000, 실측 보정 3.483 (J1 12.0V일 때 10337mV 표시, 2026-12-02). flight.c VBAT_CAL과 같게 */
#define MPU_W    0xD0           /* 주소 0x68 (AD0 = GND) */
#define MPU_R    0xD1

volatile unsigned char tick;            /* 20ms마다 +1 (메인 루프 시간 기준) */
volatile unsigned int int_count;
static unsigned int thr[4];

/* ---------- 인터럽트 ---------- */
ISR(TIMER1_OVF_vect)
{
    tick++;
}

ISR(INT4_vect)                          /* MPU-6050 데이터 준비 */
{
    int_count++;
}

/* ---------- USART1 ---------- */
static int uart1_putchar(char c, FILE *f)
{
    while (!(UCSR1A & (1 << UDRE1)));
    UDR1 = c;
    return 0;
}

/* ---------- ESC PWM ---------- */
static void esc_out(void)
{
    OCR3C = thr[0] * 2;         /* M1 */
    OCR1A = thr[1] * 2;         /* M2 */
    OCR1B = thr[2] * 2;         /* M3 */
    OCR1C = thr[3] * 2;         /* M4 */
}

static void pwm_init(void)
{
    unsigned char i;
    for (i = 0; i < 4; i++)
        thr[i] = THR_MIN;
    esc_out();                  /* 타이머 시작 전에 1000us를 먼저 넣는다 */

    ICR1 = ESC_TOP;
    TCCR1A = (1 << COM1A1) | (1 << COM1B1) | (1 << COM1C1) | (1 << WGM11);  /* Fast PWM, TOP=ICR (Mode 14) */
    TCCR1B = (1 << WGM13) | (1 << WGM12) | (1 << CS11);                     /* 분주 8 → 0.5us */
    ICR3 = ESC_TOP;
    TCCR3A = (1 << COM3C1) | (1 << WGM31);
    TCCR3B = (1 << WGM33) | (1 << WGM32) | (1 << CS31);
    DDRB |= (1 << PB5) | (1 << PB6) | (1 << PB7);
    DDRE |= (1 << PE5);
    TIMSK |= (1 << TOIE1);
}

/* ---------- TWI (배선 불량이면 멈추지 않고 0 반환) ---------- */
static unsigned char twi_wait(void)
{
    unsigned int n = 0;
    while (!(TWCR & (1 << TWINT)))
        if (++n > 60000) return 0;
    return 1;
}

static unsigned char twi_start(unsigned char sla)
{
    TWCR = (1 << TWINT) | (1 << TWSTA) | (1 << TWEN);
    if (!twi_wait()) return 0;
    TWDR = sla;
    TWCR = (1 << TWINT) | (1 << TWEN);
    if (!twi_wait()) return 0;
    return (TWSR & 0xF8) == 0x18 || (TWSR & 0xF8) == 0x40;   /* SLA+W / SLA+R ACK */
}

static unsigned char twi_write(unsigned char d)
{
    TWDR = d;
    TWCR = (1 << TWINT) | (1 << TWEN);
    if (!twi_wait()) return 0;
    return (TWSR & 0xF8) == 0x28;
}

static unsigned char twi_read(unsigned char ack)
{
    TWCR = (1 << TWINT) | (1 << TWEN) | (ack ? (1 << TWEA) : 0);
    twi_wait();
    return TWDR;
}

static void twi_stop(void)
{
    TWCR = (1 << TWINT) | (1 << TWSTO) | (1 << TWEN);
}

static unsigned char mpu_write(unsigned char reg, unsigned char val)
{
    unsigned char ok = twi_start(MPU_W) && twi_write(reg) && twi_write(val);
    twi_stop();
    return ok;
}

static unsigned char mpu_read(unsigned char reg, unsigned char *buf, unsigned char n)
{
    unsigned char i;
    if (!(twi_start(MPU_W) && twi_write(reg) && twi_start(MPU_R))) {
        twi_stop();
        return 0;
    }
    for (i = 0; i < n; i++)
        buf[i] = twi_read(i < n - 1);
    twi_stop();
    return 1;
}

/* ---------- MPU-6050 ---------- */
static unsigned char imu_init(void)
{
    unsigned char who;
    if (!mpu_read(0x75, &who, 1)) {
        printf("IMU: I2C no ACK (SDA/SCL/5V/GND check), 'i' to retry\n\r");
        return 0;
    }
    printf("IMU: WHO_AM_I = 0x%02X (expect 0x68)\n\r", who);
    mpu_write(0x6B, 0x01);              /* PWR_MGMT_1: 깨우기, 클럭 = 자이로 X PLL */
    _delay_ms(10);
    mpu_write(0x1A, 0x03);              /* CONFIG: DLPF 44Hz (자이로 1kHz) */
    mpu_write(0x19, 9);                 /* SMPLRT_DIV: 1kHz/(1+9) = 100Hz */
    mpu_write(0x1B, 0x00);              /* 자이로 ±250dps (131 LSB/dps) */
    mpu_write(0x1C, 0x00);              /* 가속도 ±2g (16384 LSB/g) */
    mpu_write(0x38, 0x01);              /* INT_ENABLE: 데이터 준비 */
    return 1;
}

static void imu_print(unsigned int hz)
{
    unsigned char b[14];
    int ax, ay, az, t, gx, gy, gz;

    if (!mpu_read(0x3B, b, 14)) {
        printf("IMU read fail\n\r");
        return;
    }
    ax = (b[0] << 8) | b[1];
    ay = (b[2] << 8) | b[3];
    az = (b[4] << 8) | b[5];
    t  = (b[6] << 8) | b[7];
    gx = (b[8] << 8) | b[9];
    gy = (b[10] << 8) | b[11];
    gz = (b[12] << 8) | b[13];

    printf("A mg %6ld %6ld %6ld | G dps %4d %4d %4d | T %ld | INT %u Hz\n\r",
           (long)ax * 1000 / 16384, (long)ay * 1000 / 16384, (long)az * 1000 / 16384,
           gx / 131, gy / 131, gz / 131,
           (long)t * 10 / 340 + 365,    /* 0.1도 단위: raw/340 + 36.53 */
           hz);
    mpu_read(0x3A, b, 1);               /* INT_STATUS 읽어 인터럽트 해제 */
}

/* ---------- 배터리 전압 (ADC0, AVCC 5V 기준) ---------- */
static void vbat_print(void)
{
    unsigned int adc;
    ADCSRA |= (1 << ADSC);
    while (ADCSRA & (1 << ADSC));
    adc = ADC;
    printf("VBAT %lu mV (ADC %u, PF0 %lu mV)\n\r",
           (unsigned long)adc * 5 * VBAT_CAL / 1023, adc, (unsigned long)adc * 5000 / 1023);
}

static void help(void)
{
    printf("\n\rHW test: b BT, i IMU, v VBAT, h help\n\r"
           "PWM: 1-4 select, 0 all, w/s +-%d us, x stop\n\r", THR_STEP);
}

int main(void)
{
    unsigned char c, i, d, last, sel = 0, mode = 'b', imu_ok;
    unsigned char t_sec = 0, t_imu = 0;
    unsigned int sec = 0, hz = 0;

    pwm_init();

    UBRR1H = 0;
    UBRR1L = UBRR_VAL;
    UCSR1B = (1 << TXEN1) | (1 << RXEN1);
    UCSR1C = (1 << UCSZ11) | (1 << UCSZ10);
    fdevopen(uart1_putchar, 0);

    ADMUX = (1 << REFS0);               /* AVCC 기준, ADC0 */
    ADCSRA = (1 << ADEN) | (1 << ADPS2) | (1 << ADPS1) | (1 << ADPS0);  /* 분주 128 → 125kHz */

    TWSR = 0;
    TWBR = 72;                          /* I2C 100kHz: (16MHz/100kHz - 16) / 2 */

    DDRE &= ~(1 << PE4);                /* IMU_INT 입력 */
    EICRB |= (1 << ISC41) | (1 << ISC40);  /* INT4 상승 에지 */
    EIMSK |= (1 << INT4);
    sei();

    help();
    _delay_ms(100);                     /* MPU-6050 전원 안정 */
    imu_ok = imu_init();
    last = tick;

    while (1) {
        /* 키 처리 */
        if (UCSR1A & (1 << RXC1)) {
            c = UDR1;
            if (c == 'b' || c == 'i' || c == 'v') {
                mode = c;
                if (c == 'i' && !imu_ok)
                    imu_ok = imu_init();
            } else if (c == 'h') {
                help();
            } else if (c >= '0' && c <= '4') {
                sel = c - '0';
                printf("sel=%u (0=all)\n\r", sel);
            } else if (c == 'w' || c == 's' || c == 'x' || c == ' ') {
                for (i = 0; i < 4; i++) {
                    if (c == 'x' || c == ' ')
                        thr[i] = THR_MIN;
                    else if (sel != 0 && sel != i + 1)
                        continue;
                    else if (c == 'w' && thr[i] + THR_STEP <= THR_MAX)
                        thr[i] += THR_STEP;
                    else if (c == 's' && thr[i] - THR_STEP >= THR_MIN)
                        thr[i] -= THR_STEP;
                }
                esc_out();
                printf("PWM sel=%u M1=%u M2=%u M3=%u M4=%u\n\r", sel, thr[0], thr[1], thr[2], thr[3]);
            } else {
                printf("echo '%c' (0x%02X)\n\r", c, c);
            }
        }

        /* 20ms 단위 시간 진행 (printf가 오래 걸려도 밀린 만큼 더함) */
        d = tick - last;
        if (d == 0)
            continue;
        last += d;
        t_sec += d;
        t_imu += d;

        if (t_sec >= 50) {              /* 1초 */
            t_sec -= 50;
            cli();
            hz = int_count;
            int_count = 0;
            sei();
            sec++;
            if (mode == 'b')
                printf("alive %u\n\r", sec);
            if (mode == 'v')
                vbat_print();
        }
        if (t_imu >= 10) {              /* 0.2초 */
            t_imu = 0;
            if (mode == 'i' && imu_ok)
                imu_print(hz);
        }
    }
}
