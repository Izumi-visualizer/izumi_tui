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

#include <ctype.h>
#include <string.h>

#include "command_tree.h"
#include "commands.h"
#include "error.h"

/* Scan once to count/validate, then again to remove quotes in place. */
static int scan_command(const char *input, char *output, char *argv[]) {
    int words = 0;
    while (isspace((unsigned char)*input)) ++input;
    while (*input != '\0') {
        char quote = (*input == '"' || *input == '\'') ? *input++ : '\0';
        if (argv != NULL) argv[words] = output;
        while (*input != '\0' && (quote ? *input != quote : !isspace((unsigned char)*input))) {
            if (quote == '"' && *input == '\\' && (input[1] == '"' || input[1] == '\\'))
                ++input;
            if (output != NULL) *output++ = *input;
            ++input;
        }
        if (quote) {
            if (*input != quote) return -2;
            ++input;
            if (*input != '\0' && !isspace((unsigned char)*input)) return -2;
        }
        while (isspace((unsigned char)*input)) ++input;
        if (output != NULL) *output++ = '\0';
        ++words;
    }
    return words - 1;
}

int command_arg_count(const char *command) {
    return scan_command(command, NULL, NULL);
}

void split_command_arguments(char *command, int argc, char *argv[]) {
    if (argc >= 0) scan_command(command, command, argv);
}

ErrorKind traverse_command_tree(ApplicationData *app_data, const Command commands[], size_t commands_length, const char * command_name, int argc, const char * argv[]) {
    for (unsigned int i = 0; i < commands_length; ++i) {
        if (strcmp(command_name, commands[i].cmd) != 0) continue;
        const Command * const command = commands + i;
        
        switch (command->type) {
        case COMMAND_TYPE_ARGLIST:
            return command->arglist.callback(app_data, argc, argv);
        case COMMAND_TYPE_FIXED_ARGLIST:
            if (argc != command->fixed_arglist.argc) return ERROR_WRONG_AMOUNT_ARGS;
            return command->fixed_arglist.callback(app_data, argv);
        case COMMAND_TYPE_NO_ARGS:
            if (argc != 0) return ERROR_WRONG_AMOUNT_ARGS;
            return command->no_args.callback(app_data);
        case COMMAND_TYPE_SUBCOMMAND:
            if (argc == 0) return ERROR_SUBCOMMAND_EMPTY;
            return traverse_command_tree(app_data, command->subcommand.subcommands, command->subcommand.subcommands_length, argv[0], argc - 1, argv + 1);
        case COMMAND_TYPE_ALIAS:
            return traverse_command_tree(app_data, command + 1, commands_length - i - 1, command->alias.real_cmd, argc, argv);
        }
    }
    
    // If we arrive here, nothing has matched
    return ERORR_WRONG_COMMAND;
}

ErrorKind run_command(ApplicationData *app_data) {
    if (app_data->command == NULL) return ERROR_EMPTY_COMMAND;
    char command[strlen(app_data->command) + 1];
    strcpy(command, app_data->command);

    int argc = command_arg_count(command);
    if (argc == -1) return ERROR_EMPTY_COMMAND; // Empty command
    if (argc < 0) return ERROR_WRONG_ARGS;

    char * argv[argc+1]; // Contains the command, we later get rid of it
    split_command_arguments(command, argc, argv);

    const char * command_name = argv[0];
    const char ** command_argv = (const char **) argv + 1; // argv won't be modified from this point on
    
    return traverse_command_tree(app_data, COMMANDS, sizeof(COMMANDS) / sizeof(COMMANDS[0]), command_name, argc, command_argv);
}

// Accessors for COMMANDS arrays so other C files can use them without
// including the command definitions directly.
const Command *get_root_commands(size_t *len) {
    if (len) *len = sizeof(COMMANDS) / sizeof(COMMANDS[0]);
    return COMMANDS;
}

const Command *get_panel_commands(size_t *len) {
    if (len) *len = sizeof(PANEL_COMMANDS) / sizeof(PANEL_COMMANDS[0]);
    return PANEL_COMMANDS;
}
