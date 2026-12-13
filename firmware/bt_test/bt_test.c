/* HC-06 블루투스 시험: USART1 (PD2=RXD1 좌 24, PD3=TXD1 좌 25), 9600 8N1
 * - 받은 문자를 그대로 돌려보내고, 1초마다 alive 카운터 출력
 * - 판정: alive가 올라오면 TX 경로(PD3 → 분압 → HC-06 RX) 정상,
 *         키를 누르면 echo가 오면 RX 경로(HC-06 TX → PD2) 정상
 */
#define F_CPU 16000000UL
#include <avr/io.h>
#include <util/delay.h>
#include <stdio.h>

#define UBRR_VAL 103    /* 9600 (HC-06 기본). 유선 19200은 51 */

static int uart1_putchar(char c, FILE *f)
{
    while (!(UCSR1A & (1 << UDRE1)));
    UDR1 = c;
    return 0;
}

int main(void)
{
    unsigned int sec = 0, ms = 0;
    unsigned char c;

    UBRR1H = 0;
    UBRR1L = UBRR_VAL;
    UCSR1B = (1 << TXEN1) | (1 << RXEN1);
    UCSR1C = (1 << UCSZ11) | (1 << UCSZ10);
    fdevopen(uart1_putchar, 0);

    printf("\n\rBT test: press any key\n\r");

    while (1) {
        if (UCSR1A & (1 << RXC1)) {
            c = UDR1;
            printf("echo '%c' (0x%02X)\n\r", c, c);
        }
        _delay_ms(1);
        if (++ms >= 1000) {
            ms = 0;
            printf("alive %u\n\r", ++sec);
        }
    }
}
