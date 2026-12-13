/* HC-SR04 단독 시험: TRIG=PE7(좌 9), ECHO=PE6/INT6(좌 8) (PCB v4_opt), USART1 9600 출력 (HC-06) */
#define F_CPU 16000000UL
#include <avr/io.h>
#include <avr/interrupt.h>
#include <util/delay.h>
#include <stdio.h>

volatile unsigned int t_rise;
volatile unsigned int echo_ticks;   /* Timer1 4us 단위 */
volatile unsigned char echo_done;

ISR(INT6_vect)
{
    if (PINE & (1 << PE6)) {
        t_rise = TCNT1;
    } else {
        echo_ticks = TCNT1 - t_rise;    /* 16비트 랩어라운드 자동 처리 (최대 262ms) */
        echo_done = 1;
    }
}

static int uart1_putchar(char c, FILE *f)
{
    while (!(UCSR1A & (1 << UDRE1)));
    UDR1 = c;
    return 0;
}

int main(void)
{
    unsigned char i;
    unsigned long mm;

    /* USART1 9600 8N1 (HC-06 기본). 유선 19200은 51 */
    UBRR1H = 0;
    UBRR1L = 103;
    UCSR1B = (1 << TXEN1) | (1 << RXEN1);
    UCSR1C = (1 << UCSZ11) | (1 << UCSZ10);
    fdevopen(uart1_putchar, 0);

    DDRE |= (1 << PE7);                 /* TRIG 출력 */
    DDRE &= ~(1 << PE6);                /* ECHO 입력 */

    /* ponytail: 시험용으로 Timer1 사용. 나중에 Timer1은 ESC PWM(OC1A/B/C)이므로 본 펌웨어에서 타이머 재배정 */
    TCCR1A = 0;
    TCCR1B = (1 << CS11) | (1 << CS10); /* 분주 64 → 4us/tick */

    EICRB |= (1 << ISC60);              /* INT6 양 에지 */
    EIMSK |= (1 << INT6);
    sei();

    printf("HC-SR04 test\n\r");

    while (1) {
        echo_done = 0;
        PORTE |= (1 << PE7);
        _delay_us(12);
        PORTE &= ~(1 << PE7);

        for (i = 0; i < 40 && !echo_done; i++)  /* 최대 40ms 대기 */
            _delay_ms(1);

        if (echo_done) {
            mm = (unsigned long)echo_ticks * 20 / 29;   /* 4us × 10 / 58 */
            printf("%lu.%lu cm\n\r", mm / 10, mm % 10);
        } else {
            printf("no echo\n\r");
        }
        _delay_ms(100);                 /* 측정 주기 60ms 이상 */
    }
}
