#include "eeprom.h"

enum { UNSELECTED, AWAIT_START, COMMAND, DATA, READ_OUT, ARMED, COMPLETE };
enum { NO_PROGRAM, PROGRAM_WRITE, PROGRAM_ERASE, PROGRAM_ERASE_ALL, PROGRAM_WRITE_ALL };
/* The two opcode bits; zero selects a command by the top two address bits. */
enum { OP_EXTENDED, OP_WRITE, OP_READ, OP_ERASE };
enum { EXTENDED_EWDS, EXTENDED_WRAL, EXTENDED_ERAL, EXTENDED_EWEN };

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
static void decode(jw_eeprom *chip, const uint16_t *cells)
{
    const uint32_t opcode = chip->shift >> 6, address = chip->shift & (JW_EEPROM_WORDS - 1u);
    chip->address = address;
    switch (opcode) {
    case OP_READ:
        next_phase(chip, READ_OUT);
        chip->shift = cells[address];
        chip->output = 0;   /* the dummy bit */
        break;
    case OP_WRITE:
        next_phase(chip, DATA);
        chip->command = PROGRAM_WRITE;
        break;
    case OP_ERASE:
        next_phase(chip, ARMED);
        chip->command = PROGRAM_ERASE;
        break;
    default:    /* the top two address bits select the command */
        switch (address >> 4) {
        case EXTENDED_WRAL:
            next_phase(chip, DATA);
            chip->command = PROGRAM_WRITE_ALL;
            break;
        case EXTENDED_ERAL:
            next_phase(chip, ARMED);
            chip->command = PROGRAM_ERASE_ALL;
            break;
        default:
            next_phase(chip, COMPLETE);
            chip->write_enabled = address >> 4 == EXTENDED_EWEN;
        }
    }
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
        if (++chip->bits == 8) decode(chip, cells);
        return 1;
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
    const uint32_t address = chip->program_address & (JW_EEPROM_WORDS - 1u);
    const uint16_t data = (uint16_t)chip->program_data;
    unsigned i;
    switch (chip->program) {
    case PROGRAM_WRITE: cells[address] = data; break;
    case PROGRAM_ERASE: cells[address] = 0xffff; break;
    case PROGRAM_ERASE_ALL: jw_eeprom_erase(cells); break;
    case PROGRAM_WRITE_ALL:
        for (i = 0; i < JW_EEPROM_WORDS; ++i) cells[i] = data;
        break;
    default: break;
    }
    chip->program = NO_PROGRAM;
}

void jw_eeprom_tick(jw_eeprom *chip)
{
    if (chip->busy) --chip->busy;
}
