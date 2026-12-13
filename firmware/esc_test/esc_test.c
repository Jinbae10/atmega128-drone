/* ESC·모터 단독 시험: PE5(OC3C) 하드웨어 PWM 사용
 * - 연결: ESC 흰선(신호) -> PE5, ESC 검정선(GND) -> 공통 GND (빨간 5V선은 미연결/절연)
 * - 순서: 프롭 제거 -> 펌웨어 업로드 -> 전원 인가 -> 아밍음 확인 -> 10초 회전 / 3초 정지 반복
 * - 판정: 시작할 때만 두 번 튀고 10초 내내 부드러우면 정상(센서리스 기동).
 *         도는 중간에도 튀면 디싱크 -> THR_RUN 1400, 서플라이 전류 제한, 납땜 확인
 */
#define F_CPU 16000000UL
#include <avr/io.h>
#include <util/delay.h>

/* 타이머3 분주비 8 -> 1틱 = 0.5us
 * 50Hz 주기(20,000us): ICR3 = 39999
 * 400Hz 주기(2,500us): ICR3 = 4999
 */
#define ESC_TOP     39999     /* 50Hz (현재 아밍 정상) */
#define THR_STOP    1000      /* 정지 / 아밍 기준 펄스 폭 (us) */
#define THR_RUN     1300      /* 회전 펄스 폭 (us). 도는 중 튀면 1400까지 */
#define ARM_MS      4000      /* 전원 인가 후 정지 신호 유지 시간 (ms) */
#define RUN_SEC     10        /* 회전 시간 (s). 기동 후에도 튀는지 보려고 길게 */
#define STOP_MS     3000      /* 정지 시간 (ms) */

static inline void set_pulse_us(uint16_t us)
{
    OCR3C = us * 2;           /* 0.5us 단위이므로 2를 곱함 */
}

int main(void)
{
    uint8_t i;

    /* 타이머 시작 전에 정지 펄스를 먼저 넣어 첫 주기부터 1000us 출력 */
    set_pulse_us(THR_STOP);
    ICR3 = ESC_TOP;
    TCCR3A = (1 << COM3C1) | (1 << WGM31);                  /* Fast PWM, TOP = ICR3 (Mode 14) */
    TCCR3B = (1 << WGM33) | (1 << WGM32) | (1 << CS31);     /* 분주비 8 (0.5us/tick) */
    DDRE |= (1 << PE5);       /* PE5(OC3C) 출력 */

    _delay_ms(ARM_MS);

    while (1)
    {
        set_pulse_us(THR_RUN);
        for (i = 0; i < RUN_SEC; i++)     /* _delay_ms는 한 번에 긴 값을 주면 정밀도가 떨어져 1초씩 나눔 */
            _delay_ms(1000);

        set_pulse_us(THR_STOP);
        _delay_ms(STOP_MS);
    }
}
