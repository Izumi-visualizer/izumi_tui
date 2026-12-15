/*
 * This file is part of Izumi.
 *
 * Izumi is free software: you can redistribute it and/or modify it under the
 * terms of the GNU General Public License as published by the Free Software
 * Foundation, either version 3 of the License, or (at your option) any later
 * version.
 *
 * Izumi is distributed in the hope that it will be useful, but WITHOUT ANY
 * WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS
 * FOR A PARTICULAR PURPOSE. See the GNU General Public License for more
 * details.
 *
 * You should have received a copy of the GNU General Public License along with
 * Izumi. If not, see <https://www.gnu.org/licenses/>.
 */

#ifndef ERROR_H
#define ERROR_H

#include "i18n.h"

enum ErrorKind_e {
    ERORR_WRONG_COMMAND = 0,
    ERROR_EMPTY_COMMAND,
    ERROR_WRONG_AMOUNT_ARGS,
    ERROR_WRONG_ARGS,
    ERROR_SUBCOMMAND_EMPTY,
    ERROR_ON_EXE,
    ERROR_FILE_NOT_EXISTS,
    ERROR_NOT_A_FILE,
    ERROR_TRACE_READ,
    ERROR_NO_WINDOW,
    ERROR_NO_TRACE_OPEN,
    ERROR_NO_RESULT,
    ERROR_IDX_BIGGER,
    ERROR_RELOAD_TRACE,
    ERROR_NO_JUMP,
    ERROR_CLIP_EMPTY,
    ERROR_CLIP_WRITE,
    ERROR_CLIP_EXISTS,
    ERROR_NO_INSTRUCTION,
    ERROR_NO_FLUSH_BURST,
    ERROR_DIVERGENCE_PANEL,
    ERROR_DIVERGENCE_TRACE,
    ERROR_DIVERGENCE_PC,
    ERROR_COMPARISON_INSTRUCTION,

    ERRORS_AMOUNT,
    NO_ERROR
};

typedef enum ErrorKind_e ErrorKind;

/* Translated with _() where displayed. */
static char *error_msg[ERRORS_AMOUNT] = {
    N_("Wrong command"),
    N_("Empty command"),
    N_("Wrong amount of arguments on the command"),
    N_("Wrong arguments on the command"),
    N_("Command with subcommands empty"),
    N_("Error on execution of command"),
    N_("File does not exist"),
    N_("File is not a file"),
    N_("Could not read trace"),
    N_("No window created"),
    N_("No trace open on the focused panel"),
    N_("No result on the search"),
    N_("Index is bigger than array"),
    N_("Reload failed; keeping the open trace"),
    N_("No jump in that direction"),
    N_("No instructions overlap the marker range"),
    N_("Could not write trace clip"),
    N_("Trace clip destination already exists"),
    N_("No instruction on the top row"),
    N_("No flush burst in that direction"),
    N_("Select a different panel to compare"),
    N_("Open traces in both panels"),
    N_("No PC to compare in one or both panels"),
    N_("Position both panels on an instruction"),
};

#endif
