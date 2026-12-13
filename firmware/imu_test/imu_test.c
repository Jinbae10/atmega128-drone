/* MPU-6050(GY-521) 시험 (PCB v4_opt): SCL=PD0(좌 22), SDA=PD1(좌 23), INT=PE4/INT4(좌 6)
 * USART1 9600 (HC-06)로 0.2초마다 출력
 * - 판정: WHO_AM_I = 0x68, 수평으로 두면 Az ≈ +1000mg·Ax,Ay ≈ 0,
 *         가만히 두면 G ≈ 0 dps(몇 dps 오프셋은 정상), INT ≈ 100Hz
 * - I2C 100kHz (브레드보드 배선이 길어서 400kHz 대신)
 */
#define F_CPU 16000000UL
#include <avr/io.h>
#include <avr/interrupt.h>
#include <util/delay.h>
#include <stdio.h>

#define UBRR_VAL 103            /* 9600 (HC-06 기본). 유선 19200은 51 */
#define MPU_W    0xD0           /* 주소 0x68 (AD0 = GND) */
#define MPU_R    0xD1

volatile unsigned int int_count;

ISR(INT4_vect)
{
    int_count++;
}

static int uart1_putchar(char c, FILE *f)
{
    while (!(UCSR1A & (1 << UDRE1)));
    UDR1 = c;
    return 0;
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

int main(void)
{
    unsigned char b[14], who, tick = 0;
    int ax, ay, az, t, gx, gy, gz;
    unsigned int hz = 0;

    UBRR1H = 0;
    UBRR1L = UBRR_VAL;
    UCSR1B = (1 << TXEN1) | (1 << RXEN1);
    UCSR1C = (1 << UCSZ11) | (1 << UCSZ10);
    fdevopen(uart1_putchar, 0);

    TWSR = 0;
    TWBR = 72;                          /* (16MHz/100kHz - 16) / 2 */

    DDRE &= ~(1 << PE4);                /* IMU_INT 입력 */
    EICRB |= (1 << ISC41) | (1 << ISC40);   /* INT4 상승 에지 */
    EIMSK |= (1 << INT4);
    sei();

    printf("\n\rIMU test\n\r");
    _delay_ms(100);                     /* MPU-6050 전원 안정 */

    while (!mpu_read(0x75, &who, 1)) {
        printf("I2C no ACK: SDA/SCL/5V/GND check\n\r");
        _delay_ms(1000);
    }
    printf("WHO_AM_I = 0x%02X (expect 0x68)\n\r", who);

    mpu_write(0x6B, 0x01);              /* PWR_MGMT_1: 깨우기, 클럭 = 자이로 X PLL */
    _delay_ms(10);
    mpu_write(0x1A, 0x03);              /* CONFIG: DLPF 44Hz (자이로 1kHz) */
    mpu_write(0x19, 9);                 /* SMPLRT_DIV: 1kHz/(1+9) = 100Hz */
    mpu_write(0x1B, 0x00);              /* 자이로 ±250dps (131 LSB/dps) */
    mpu_write(0x1C, 0x00);              /* 가속도 ±2g (16384 LSB/g) */
    mpu_write(0x38, 0x01);              /* INT_ENABLE: 데이터 준비 */

    while (1) {
        _delay_ms(200);
        if (++tick >= 5) {              /* 1초마다 INT 횟수 갱신 */
            tick = 0;
            cli();
            hz = int_count;
            int_count = 0;
            sei();
        }

        if (!mpu_read(0x3B, b, 14)) {
            printf("read fail\n\r");
            continue;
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
               (long)t * 10 / 340 + 365,     /* 0.1도 단위: raw/340 + 36.53 */
               hz);
        mpu_read(0x3A, b, 1);           /* INT_STATUS 읽어 인터럽트 해제 */
    }
}
