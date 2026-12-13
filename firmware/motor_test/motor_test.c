/* 모터 4개 순차 시험 (PCB v4_opt): M1=PE5/OC3C(좌 7), M2/M3/M4=PB5/PB6/PB7=OC1A/B/C(좌 16/17/18)
 * - 키 입력 없이 자동: 아밍 4초 → M1 3초 회전 → 2초 정지 → M2 … → M4 → 반복
 * - 아무 키나 받으면 전부 1000us로 정지하고 멈춤 (다시 하려면 리셋)
 * - 진행 상황은 USART1 9600으로 출력 (HC-06 또는 AR-UART2USB)
 * !! 프롭 제거. 배터리 → ESC는 직접 연결, 브레드보드에는 ESC 흰선(신호)·검정(GND)만 !!
 * - 판정: 전원 3비프 → 저음 1회 → 고음 1회(아밍) 후 M1→M4 차례로 부드럽게 회전
 *         도는 중간에 튀면 THR_RUN 1400, 회전 방향은 모터 3선 중 아무 두 선을 바꿔 조정
 */
#define F_CPU 16000000UL
#include <avr/io.h>
#include <util/delay.h>
#include <stdio.h>

#define UBRR_VAL 103            /* 9600 (HC-06 기본). 유선 19200은 51 */
#define ESC_TOP  39999          /* 0.5us 단위, 20ms = 50Hz */
#define THR_STOP 1000           /* 정지 / 아밍 (us) */
#define THR_RUN  1300           /* 회전 (us). 튀면 1400까지 */
#define ARM_MS   4000
#define RUN_MS   3000
#define STOP_MS  2000

static int uart1_putchar(char c, FILE *f)
{
    while (!(UCSR1A & (1 << UDRE1)));
    UDR1 = c;
    return 0;
}

static void esc_set(unsigned char m, unsigned int us)  /* m: 0=전체, 1~4 */
{
    if (m == 0 || m == 1) OCR3C = us * 2;
    if (m == 0 || m == 2) OCR1A = us * 2;
    if (m == 0 || m == 3) OCR1B = us * 2;
    if (m == 0 || m == 4) OCR1C = us * 2;
}

/* ms 동안 기다리되 키가 들어오면 전체 정지 후 멈춤 */
static void wait_ms(unsigned int ms)
{
    while (ms--) {
        if (UCSR1A & (1 << RXC1)) {
            esc_set(0, THR_STOP);
            printf("STOP (key). reset to restart\n\r");
            while (1);
        }
        _delay_ms(1);
    }
}

int main(void)
{
    unsigned char m;

    esc_set(0, THR_STOP);       /* 타이머 시작 전에 1000us를 먼저 넣는다 */
    ICR1 = ESC_TOP;
    TCCR1A = (1 << COM1A1) | (1 << COM1B1) | (1 << COM1C1) | (1 << WGM11);  /* Fast PWM, TOP=ICR (Mode 14) */
    TCCR1B = (1 << WGM13) | (1 << WGM12) | (1 << CS11);                     /* 분주 8 → 0.5us */
    ICR3 = ESC_TOP;
    TCCR3A = (1 << COM3C1) | (1 << WGM31);
    TCCR3B = (1 << WGM33) | (1 << WGM32) | (1 << CS31);
    DDRB |= (1 << PB5) | (1 << PB6) | (1 << PB7);
    DDRE |= (1 << PE5);

    UBRR1H = 0;
    UBRR1L = UBRR_VAL;
    UCSR1B = (1 << TXEN1) | (1 << RXEN1);
    UCSR1C = (1 << UCSZ11) | (1 << UCSZ10);
    fdevopen(uart1_putchar, 0);

    printf("\n\rMotor test: arming %d ms (any key = stop)\n\r", ARM_MS);
    wait_ms(ARM_MS);

    while (1) {
        for (m = 1; m <= 4; m++) {
            printf("M%u run %u us\n\r", m, THR_RUN);
            esc_set(m, THR_RUN);
            wait_ms(RUN_MS);
            esc_set(m, THR_STOP);
            printf("M%u stop\n\r", m);
            wait_ms(STOP_MS);
        }
    }
}
