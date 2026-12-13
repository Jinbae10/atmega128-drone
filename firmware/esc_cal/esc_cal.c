/* ESC 4개 스로틀 범위 캘리브레이션 (BLHeli_S, 1000~2000us로 통일) - PCB v4_opt 핀
 * M1=PE5/OC3C, M2/M3/M4=PB5/PB6/PB7=OC1A/B/C, USART1 9600 (HC-06)
 *
 * !! 프롭 반드시 제거. 끝나면 바로 hw_test/flight hex로 다시 프로그래밍 !!
 *
 * BLHeli_S는 전원이 들어올 때부터 최대 스로틀이 와 있어야 캘리브레이션에 들어간다
 * (전원 후 몇 초 뒤에 2000us를 주면 거부하고 n에서 그냥 아밍됨, 2026-12-12 확인).
 * 그래서 부팅하자마자 2000us를 낸다. 아밍된 ESC에 2000us가 들어가지 않도록
 * 프로그래밍할 때는 J3(ESC 신호)를 뽑아 둔다.
 *
 * 순서 (datasheet/ESC_BLHeli_S_SiLabs_Rev16.x.md 3.2)
 *  1. J3 뽑기 → 이 hex 프로그래밍 → 배터리 분리 → J3 꽂기 → 배터리 연결
 *  2. 3비프 → 저음 → 틱 반복 → 약 3초 뒤 상승 멜로디(최대 2000us 저장)
 *  3. Tera Term(COM8 9600) 연결 → n 키 → 1000us
 *  4. 틱틱 반복 → 약 3초 뒤 하강 멜로디(최소 1000us 저장) → 끝
 */
#define F_CPU 16000000UL
#include <avr/io.h>
#include <stdio.h>

#define UBRR_VAL 103            /* 9600 */
#define ESC_TOP  39999          /* 0.5us 단위, 50Hz */
#define THR_HI   2000
#define THR_LO   1000

static int uart1_putchar(char c, FILE *f)
{
    while (!(UCSR1A & (1 << UDRE1)));
    UDR1 = c;
    return 0;
}

static void esc_all(unsigned int us)
{
    OCR3C = OCR1A = OCR1B = OCR1C = us * 2;
}

int main(void)
{
    esc_all(THR_HI);            /* 타이머 시작 전에 2000us: ESC 전원과 동시에 최대 스로틀 */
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

    printf("\n\rESC CAL (props OFF): 2000us. after rising melody press n\n\r");
    while (1) {
        while (!(UCSR1A & (1 << RXC1)));
        if (UDR1 == 'n')
            break;
    }
    esc_all(THR_LO);
    printf("1000us. wait falling melody, then reflash hw_test\n\r");
    while (1);
}
