/* ESC PWM 4채널 시험 (PCB v4_opt): M1=PE5/OC3C(좌 7), M2/M3/M4=PB5/PB6/PB7=OC1A/B/C(좌 16/17/18)
 * USART1 9600 (HC-06)로 조작. 50Hz, 부팅 직후 1000us 유지(아밍, 캘리브레이션 진입 방지)
 * !! 프롭 제거 !!
 * 키: 1~4 모터 선택, 0 전체 선택, w +50us, s -50us, x 또는 스페이스 전체 정지
 * - ESC 없이 확인: 멀티미터 DC로 각 핀 약 0.25V(1000us/20ms = 5%), 신호 없으면 0V
 */
#define F_CPU 16000000UL
#include <avr/io.h>
#include <stdio.h>

#define UBRR_VAL 103            /* 9600 (HC-06 기본). 유선 19200은 51 */
#define ESC_TOP  39999          /* 0.5us 단위, 20ms = 50Hz */
#define THR_MIN  1000
#define THR_MAX  1300           /* ponytail: 시험 상한. 전류 측정 때만 올린다 */
#define THR_STEP 50

static unsigned int thr[4];

static int uart1_putchar(char c, FILE *f)
{
    while (!(UCSR1A & (1 << UDRE1)));
    UDR1 = c;
    return 0;
}

static void esc_out(void)
{
    OCR3C = thr[0] * 2;         /* M1 */
    OCR1A = thr[1] * 2;         /* M2 */
    OCR1B = thr[2] * 2;         /* M3 */
    OCR1C = thr[3] * 2;         /* M4 */
}

int main(void)
{
    unsigned char c, i, sel = 0;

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

    UBRR1H = 0;
    UBRR1L = UBRR_VAL;
    UCSR1B = (1 << TXEN1) | (1 << RXEN1);
    UCSR1C = (1 << UCSZ11) | (1 << UCSZ10);
    fdevopen(uart1_putchar, 0);

    printf("\n\rPWM test: 1-4 select, 0 all, w/s +-%d, x stop\n\r", THR_STEP);

    while (1) {
        if (!(UCSR1A & (1 << RXC1)))
            continue;
        c = UDR1;

        if (c >= '0' && c <= '4') {
            sel = c - '0';
        } else if (c == 'w' || c == 's') {
            for (i = 0; i < 4; i++) {
                if (sel != 0 && sel != i + 1)
                    continue;
                if (c == 'w' && thr[i] + THR_STEP <= THR_MAX)
                    thr[i] += THR_STEP;
                if (c == 's' && thr[i] - THR_STEP >= THR_MIN)
                    thr[i] -= THR_STEP;
            }
        } else if (c == 'x' || c == ' ') {
            for (i = 0; i < 4; i++)
                thr[i] = THR_MIN;
        } else {
            continue;
        }
        esc_out();
        printf("sel=%u(0=all) M1=%u M2=%u M3=%u M4=%u\n\r",
               sel, thr[0], thr[1], thr[2], thr[3]);
    }
}
