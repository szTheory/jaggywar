#include "eeprom.h"

enum { UNSELECTED, AWAIT_START, COMMAND, DATA, READ_OUT, ARMED, COMPLETE };
enum { NO_PROGRAM, PROGRAM_WRITE };
/* The two opcode bits; zero selects a command by the top two address bits. */
enum { OP_EXTENDED, OP_WRITE, OP_READ };
enum { EXTENDED_EWEN = 3 };

void jw_eeprom_erase(uint16_t *cells)
{
    unsigned i;
    for (i = 0; i < JW_EEPROM_WORDS; ++i) cells[i] = 0xffff;
}

static void next_phase(jw_eeprom *chip, uint32_t phase)
{
    chip->phase = phase;
    chip->shift = chip->bits = 0;
}

void jw_eeprom_pulse(jw_eeprom *chip)
{
    if (chip->busy) return;
    if (chip->phase == ARMED && chip->write_enabled) {
        chip->program = chip->command;
        chip->program_address = chip->address;
        chip->program_data = chip->shift;
        /* The tick of the pulsing instruction is not part of the busy time. */
        chip->busy = JW_EEPROM_BUSY_TICKS + 1u;
    }
    next_phase(chip, AWAIT_START);
}

/* Eight bits after the start bit: two of opcode, six of address. */
static int decode(jw_eeprom *chip, const uint16_t *cells)
{
    const uint32_t opcode = chip->shift >> 6, address = chip->shift & (JW_EEPROM_WORDS - 1u);
    chip->address = address;
    if (opcode == OP_READ) {
        next_phase(chip, READ_OUT);
        chip->shift = cells[address];
        chip->output = 0;   /* the dummy bit */
    } else if (opcode == OP_WRITE) {
        next_phase(chip, DATA);
        chip->command = PROGRAM_WRITE;
    } else if (opcode == OP_EXTENDED && address >> 4 == EXTENDED_EWEN) {
        next_phase(chip, COMPLETE);
        chip->write_enabled = 1;
    } else return 0;
    return 1;
}

int jw_eeprom_clock_write(jw_eeprom *chip, const uint16_t *cells, uint32_t data_in)
{
    if (chip->busy) return 0;
    switch (chip->phase) {
    case AWAIT_START:
        if (!data_in) return 0;
        next_phase(chip, COMMAND);
        return 1;
    case COMMAND:
        chip->shift = chip->shift << 1 | (data_in & 1u);
        return ++chip->bits < 8 ? 1 : decode(chip, cells);
    case DATA:
        chip->shift = chip->shift << 1 | (data_in & 1u);
        if (++chip->bits == 16) chip->phase = ARMED;
        return 1;
    default:
        return 0;
    }
}

int jw_eeprom_clock_read(jw_eeprom *chip)
{
    if (chip->busy || chip->phase != READ_OUT || chip->bits == 16) return 0;
    chip->output = chip->shift >> (15u - chip->bits) & 1u;
    ++chip->bits;
    return 1;
}

uint32_t jw_eeprom_do(const jw_eeprom *chip)
{
    if (chip->busy) return 0;
    return chip->phase == READ_OUT ? chip->output : 1u;
}

void jw_eeprom_apply(jw_eeprom *chip, uint16_t *cells)
{
    if (chip->program == PROGRAM_WRITE)
        cells[chip->program_address & (JW_EEPROM_WORDS - 1u)] = (uint16_t)chip->program_data;
    chip->program = NO_PROGRAM;
}

void jw_eeprom_tick(jw_eeprom *chip)
{
    if (chip->busy) --chip->busy;
}
