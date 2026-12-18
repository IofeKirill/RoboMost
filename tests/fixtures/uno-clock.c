#include <avr/io.h>
#include <util/delay.h>
int main(void){
 DDRD |= _BV(PD3) | _BV(PD2);
 PORTD |= _BV(PD2);
 TCCR2A = _BV(WGM20) | _BV(WGM21) | _BV(COM2B1);
 TCCR2B = _BV(CS22);
 for(;;){
   OCR2B=63; _delay_ms(250); OCR2B=191; _delay_ms(250);
 }
}
