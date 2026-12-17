#ifndef JW_EEPROM_H
#define JW_EEPROM_H
#include <stdint.h>

/* The 64 x 16 serial EEPROM of a cartridge. The behavior and its sources are
 * tabled in docs/native-contract.md, "Cartridge EEPROM". */
#define JW_EEPROM_WORDS 64u
/* Guest ticks the chip stays busy after a programming pulse. A software choice,
 * not a timing claim. */
#define JW_EEPROM_BUSY_TICKS 1000u

/* Serial interface state; all zero is the power-on state. The cells are kept
 * apart, so that one instruction can stage a copy of this state. */
typedef struct jw_eeprom {
    uint32_t phase;
    uint32_t shift;         /* command or data bits in; the word being read out */
    uint32_t bits;          /* bits received or sent in this phase */
    uint32_t command;       /* the programming command being received or armed */
    uint32_t address;
    uint32_t output;        /* data out during a read */
    uint32_t write_enabled;
    uint32_t busy;          /* ticks left */
    /* One programming request from a pulse, performed on commit. */
    uint32_t program, program_address, program_data;
} jw_eeprom;

void jw_eeprom_erase(uint16_t *cells);
/* The chip-select pulse, always legal. */
void jw_eeprom_pulse(jw_eeprom *chip);
/* The clock functions return 0 to refuse the access. */
int jw_eeprom_clock_write(jw_eeprom *chip, const uint16_t *cells, uint32_t data_in);
int jw_eeprom_clock_read(jw_eeprom *chip);
/* The data-out line; 1 is also "ready". */
uint32_t jw_eeprom_do(const jw_eeprom *chip);
void jw_eeprom_apply(jw_eeprom *chip, uint16_t *cells);
void jw_eeprom_tick(jw_eeprom *chip);
#endif
