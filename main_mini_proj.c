#include "stm32f412zx.h"
#include <stdint.h>

#define SEG_BLANK  0xDFu   // All segments OFF (HIGH)
#define SEG_DASH   0x9Fu   // Middle bar '-' ON (PA6 LOW)
#define SEG_ERR    0x06u   // Letter 'E' ON

typedef enum {
    STATE_IDLE = 0,
    STATE_WAIT_RANDOM,
    STATE_REACT_NOW,
    STATE_SHOW_RESULT,
    STATE_FALSE_START
} GameState_t;

static volatile uint32_t ms_ticks = 0;
static volatile uint8_t  mux_turn = 0;

static volatile uint8_t digit_hundreds = 0x40; // '0'
static volatile uint8_t digit_tens     = 0x40; // '0'
static volatile uint8_t digit_ones     = 0x40; // '0'

static volatile GameState_t game_state = STATE_IDLE;
static volatile uint32_t led_on_timestamp = 0;
static volatile uint32_t reaction_time_ms = 0;
static volatile uint32_t last_btn_tick = 0;

/* Prototypes */
void TIM3_IRQHandler(void);
void EXTI15_10_IRQHandler(void);

static uint8_t get_seg_pattern(uint8_t digit);
static void gpio_init(void);
static void tim3_1ms_init(void);
static void tim2_entropy_init(void);
static void exti13_init(void);
static void display_number(uint16_t num);
static void display_dashes(void);
static void display_false_start(void);
static uint32_t get_random_delay_ms(void);

int main(void)
{
    uint32_t wait_start = 0;
    uint32_t random_wait_duration = 0;

    gpio_init();
    tim2_entropy_init();
    exti13_init();
    tim3_1ms_init();

    /* Start showing "000" so you immediately see displays are alive */
    display_number(0);

    while (1)
    {
        switch (game_state)
        {
            case STATE_IDLE:
                break;

            case STATE_WAIT_RANDOM:
                if (random_wait_duration == 0)
                {
                    GPIOA->BSRR = (1u << (5 + 16));   // Green LED (PA5) OFF
                    display_dashes();                 // Show "---"
                    random_wait_duration = get_random_delay_ms();
                    wait_start = ms_ticks;
                }
                else if ((ms_ticks - wait_start) >= random_wait_duration)
                {
                    random_wait_duration = 0;
                    GPIOA->BSRR = (1u << 5);          // Green LED (PA5) ON!
                    led_on_timestamp = ms_ticks;      // Record start timestamp
                    game_state = STATE_REACT_NOW;
                }
                break;

            case STATE_REACT_NOW:
                if ((ms_ticks - led_on_timestamp) >= 5500u)
                {
                    GPIOA->BSRR = (1u << (5 + 16));   // Green LED OFF
                    reaction_time_ms = 999;
                    display_number(999);
                    game_state = STATE_SHOW_RESULT;
                }
                break;

            case STATE_SHOW_RESULT:
                random_wait_duration = 0;
                break;

            case STATE_FALSE_START:
                random_wait_duration = 0;
                GPIOA->BSRR = (1u << (5 + 16));       // Green LED OFF
                display_false_start();                // Show "EEE"
                break;
        }
    }
}

/* ============================================================================
 * TIM3 Interrupt Handler (Runs every 1 ms)
 * ============================================================================ */
void TIM3_IRQHandler(void)
{
    if (TIM3->SR & TIM_SR_UIF)
    {
        TIM3->SR &= ~TIM_SR_UIF;
        ms_ticks++;

        if ((ms_ticks & 0x01u) == 0)
        {
            /* Turn OFF all 3 common anodes first */
            GPIOB->BSRR = (1u << (0 + 16)) | (1u << (1 + 16)) | (1u << (2 + 16));

            if (mux_turn == 0)
            {
                GPIOA->ODR = (GPIOA->ODR & ~(0xDFu)) | (digit_hundreds & 0xDFu);
                GPIOB->BSRR = (1u << 0);   // PB0 = Hundreds ON
                mux_turn = 1;
            }
            else if (mux_turn == 1)
            {
                GPIOA->ODR = (GPIOA->ODR & ~(0xDFu)) | (digit_tens & 0xDFu);
                GPIOB->BSRR = (1u << 1);   // PB1 = Tens ON
                mux_turn = 2;
            }
            else
            {
                GPIOA->ODR = (GPIOA->ODR & ~(0xDFu)) | (digit_ones & 0xDFu);
                GPIOB->BSRR = (1u << 2);   // PB2 = Ones ON
                mux_turn = 0;
            }
        }
    }
}

/* ============================================================================
 * EXTI13 Interrupt Handler for Blue User Push Button (PC13)
 * ============================================================================ */
void EXTI15_10_IRQHandler(void)
{
    if (EXTI->PR & EXTI_PR_PR13)
    {
        EXTI->PR = EXTI_PR_PR13;

        if ((ms_ticks - last_btn_tick) < 150)
        {
            return;
        }
        last_btn_tick = ms_ticks;

        if (game_state == STATE_IDLE || game_state == STATE_SHOW_RESULT || game_state == STATE_FALSE_START)
        {
            game_state = STATE_WAIT_RANDOM;
        }
        else if (game_state == STATE_WAIT_RANDOM)
        {
            game_state = STATE_FALSE_START;
        }
        else if (game_state == STATE_REACT_NOW)
        {
            uint32_t press_timestamp = ms_ticks;
            GPIOA->BSRR = (1u << (5 + 16));   // Turn OFF Green LED

            reaction_time_ms = press_timestamp - led_on_timestamp;
            if (reaction_time_ms > 999)
            {
                reaction_time_ms = 999;
            }

            display_number((uint16_t)reaction_time_ms);
            game_state = STATE_SHOW_RESULT;
        }
    }
}

/* ============================================================================
 * Active-LOW Lookup Helper (Zero square brackets)
 * ============================================================================ */
static uint8_t get_seg_pattern(uint8_t digit)
{
    switch (digit)
    {
        case 0:  return 0x40;
        case 1:  return 0xD9;
        case 2:  return 0x84;
        case 3:  return 0x90;
        case 4:  return 0x19;
        case 5:  return 0x12;
        case 6:  return 0x02;
        case 7:  return 0xD8;
        case 8:  return 0x00;
        case 9:  return 0x10;
        default: return SEG_BLANK;
    }
}

/* ============================================================================
 * Display Helpers
 * ============================================================================ */
static void display_number(uint16_t num)
{
    if (num > 999) num = 999;

    digit_hundreds = get_seg_pattern((uint8_t)((num / 100) % 10));
    digit_tens     = get_seg_pattern((uint8_t)((num / 10)  % 10));
    digit_ones     = get_seg_pattern((uint8_t)(num % 10));
}

static void display_dashes(void)
{
    digit_hundreds = SEG_DASH;
    digit_tens     = SEG_DASH;
    digit_ones     = SEG_DASH;
}

static void display_false_start(void)
{
    digit_hundreds = SEG_ERR;
    digit_tens     = SEG_ERR;
    digit_ones     = SEG_ERR;
}

static uint32_t get_random_delay_ms(void)
{
    uint32_t entropy = TIM2->CNT ^ ms_ticks;
    return 1500u + (entropy % 3001u);
}

/* ============================================================================
 * Peripheral Initialization
 * ============================================================================ */
static void gpio_init(void)
{
    RCC->AHB1ENR |= RCC_AHB1ENR_GPIOAEN | RCC_AHB1ENR_GPIOBEN | RCC_AHB1ENR_GPIOCEN;

    GPIOA->MODER &= ~(0x0000FFFFu);
    GPIOA->MODER |=  (0x00005555u);

    GPIOB->MODER &= ~(0x0000003Fu);
    GPIOB->MODER |=  (0x00000015u);

    GPIOC->MODER &= ~(3u << (13 * 2));

    GPIOA->ODR = (GPIOA->ODR & ~(0xFFu)) | SEG_BLANK;
}

static void tim3_1ms_init(void)
{
    RCC->APB1ENR |= RCC_APB1ENR_TIM3EN;

    TIM3->PSC = 16 - 1;
    TIM3->ARR = 1000 - 1;

    TIM3->DIER |= TIM_DIER_UIE;
    NVIC_SetPriority(TIM3_IRQn, 2);
    NVIC_EnableIRQ(TIM3_IRQn);

    TIM3->CR1 |= TIM_CR1_CEN;
}

static void tim2_entropy_init(void)
{
    RCC->APB1ENR |= RCC_APB1ENR_TIM2EN;
    TIM2->PSC = 0;
    TIM2->ARR = 0xFFFFFFFFu;
    TIM2->CR1 |= TIM_CR1_CEN;
}

static void exti13_init(void)
{
    RCC->APB2ENR |= RCC_APB2ENR_SYSCFGEN;

    /* Route PC13 to EXTI13 via EXTICR4 (SYSCFG->EXTICR + 3) */
    *(SYSCFG->EXTICR + 3) &= ~(0xFu << 4);
    *(SYSCFG->EXTICR + 3) |=  (0x2u << 4);

    EXTI->IMR  |= EXTI_IMR_IM13;
    EXTI->RTSR |= EXTI_RTSR_TR13;
    EXTI->FTSR &= ~EXTI_FTSR_TR13;

    NVIC_SetPriority(EXTI15_10_IRQn, 1);
    NVIC_EnableIRQ(EXTI15_10_IRQn);
}
