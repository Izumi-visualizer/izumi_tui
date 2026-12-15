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

#ifndef COMMANDS_H
#define COMMANDS_H

#include "command_tree.h"
#include "window.h"

CommandNoArgsCallback panelcmd_j_cb;
CommandNoArgsCallback panelcmd_k_cb;

const Command PANEL_COMMANDS[] = {
    CMD_NO_ARGS("j", panelcmd_j_cb),
    CMD_NO_ARGS("k", panelcmd_k_cb),
};

CommandNoArgsCallback newpanel_cb;
CommandArglistCallback closepanel_cb;
CommandNoArgsCallback closeallpanels_cb;
CommandNoArgsCallback maximize_cb;
CommandFixedArglistCallback resizepanel_cb;
CommandFixedArglistCallback open_cb;
CommandNoArgsCallback recent_cb;
CommandFixedArglistCallback attach_cb;
CommandFixedArglistCallback savesession_cb;
CommandFixedArglistCallback opensession_cb;
CommandNoArgsCallback sources_cb;
CommandArglistCallback set_cb;
CommandNoArgsCallback panelsync_cb;
CommandNoArgsCallback paneldesync_cb;
CommandNoArgsCallback toggleemptyrows_cb;
CommandFixedArglistCallback gotocycle_cb;
CommandNoArgsCallback autocycle_cb;
CommandFixedArglistCallback findpc_cb;
CommandFixedArglistCallback findinst_cb;
CommandArglistCallback copyinst_cb;
CommandFixedArglistCallback activeat_cb;
CommandArglistCallback finddivergence_cb;
CommandArglistCallback compareinst_cb;
CommandArglistCallback filterinst_cb;
CommandNoArgsCallback next_cb;
CommandNoArgsCallback prev_cb;
CommandNoArgsCallback back_cb;
CommandNoArgsCallback forward_cb;
CommandFixedArglistCallback jumpmarker_cb;
CommandNoArgsCallback nohighlight_cb;
CommandNoArgsCallback nextflush_cb;
CommandNoArgsCallback prevflush_cb;
CommandNoArgsCallback quit_cb;
CommandNoArgsCallback help_cb;
CommandArglistCallback createmarker_cb;
CommandFixedArglistCallback removemarker_cb;
CommandFixedArglistCallback movemarker_cb;
CommandFixedArglistCallback markerdelta_cb;
CommandFixedArglistCallback alignmarkers_cb;
CommandNoArgsCallback unalignmarkers_cb;
CommandArglistCallback exportclip_cb;

const Command COMMANDS[] = {
    CMD_ALIAS("n", "newpanel"),
    CMD_NO_ARGS("newpanel", newpanel_cb),
    CMD_ALIAS("c", "closepanel"),
    CMD_ARGLIST("closepanel", closepanel_cb),
    CMD_ALIAS("ca", "closeallpanels"),
    CMD_NO_ARGS("closeallpanels", closeallpanels_cb),
    CMD_NO_ARGS("maximize", maximize_cb),
    CMD_FIXED_ARGLIST("resizepanel", 1, resizepanel_cb),
    CMD_ALIAS("o", "open"),
    CMD_FIXED_ARGLIST("open", 1, open_cb),
    CMD_NO_ARGS("recent", recent_cb),
    CMD_ALIAS("at", "attach"),
    CMD_FIXED_ARGLIST("attach", 1, attach_cb),
    CMD_FIXED_ARGLIST("savesession", 1, savesession_cb),
    CMD_FIXED_ARGLIST("opensession", 1, opensession_cb),
    CMD_NO_ARGS("sources", sources_cb),
    CMD_SUBCOMMAND("panelcmd", PANEL_COMMANDS),
    CMD_ARGLIST("set", set_cb),
    CMD_NO_ARGS("toggleemptyrows", toggleemptyrows_cb),
    CMD_FIXED_ARGLIST("gotocycle", 1, gotocycle_cb),
    CMD_NO_ARGS("autocycle", autocycle_cb),
    CMD_NO_ARGS("panelsync", panelsync_cb),
    CMD_NO_ARGS("paneldesync", paneldesync_cb),
    CMD_FIXED_ARGLIST("findpc", 1, findpc_cb),
    CMD_FIXED_ARGLIST("findinst", 1, findinst_cb),
    CMD_ARGLIST("copyinst", copyinst_cb),
    CMD_FIXED_ARGLIST("activeat", 1, activeat_cb),
    CMD_ARGLIST("finddivergence", finddivergence_cb),
    CMD_ARGLIST("compareinst", compareinst_cb),
    CMD_ARGLIST("filterinst", filterinst_cb),
    CMD_NO_ARGS("next", next_cb),
    CMD_NO_ARGS("prev", prev_cb),
    CMD_NO_ARGS("back", back_cb),
    CMD_NO_ARGS("forward", forward_cb),
    CMD_FIXED_ARGLIST("jumpmarker", 1, jumpmarker_cb),
    CMD_NO_ARGS("nohighlight", nohighlight_cb),
    CMD_NO_ARGS("nextflush", nextflush_cb),
    CMD_NO_ARGS("prevflush", prevflush_cb),
    CMD_ALIAS("q", "quit"),
    CMD_NO_ARGS("quit", quit_cb),
    CMD_NO_ARGS("help", help_cb),
    CMD_ALIAS("ctime", "createmarker"),
    CMD_ALIAS("createtimeline", "createmarker"),
    CMD_ALIAS("cmark", "createmarker"),
    CMD_ARGLIST("createmarker", createmarker_cb),
    CMD_ALIAS("rmtime", "removemarker"),
    CMD_ALIAS("removetimeline", "removemarker"),
    CMD_ALIAS("rmmark", "removemarker"),
    CMD_FIXED_ARGLIST("removemarker", 1, removemarker_cb),
    CMD_ALIAS("mvtime", "movemarker"),
    CMD_ALIAS("movetimeline", "movemarker"),
    CMD_ALIAS("mvmark", "movemarker"),
    CMD_FIXED_ARGLIST("movemarker", 2, movemarker_cb),
    CMD_FIXED_ARGLIST("markerdelta", 2, markerdelta_cb),
    CMD_FIXED_ARGLIST("alignmarkers", 3, alignmarkers_cb),
    CMD_NO_ARGS("unalignmarkers", unalignmarkers_cb),
    CMD_ARGLIST("exportclip", exportclip_cb),
};

#endif
