/* All user visible text.  tools/mkcd.py turns this table into the catalog
 * description, so keep one STR(id, "text") per entry and only append.
 * SPDX-License-Identifier: MIT */
#ifndef STRINGS_H
#define STRINGS_H

#define STRINGS \
STR(MSG_NOMEM, "Out of memory") \
STR(MSG_PROCEED, "Proceed") \
STR(MSG_ABORT, "Abort Install") \
STR(MSG_HELP, "Help...") \
STR(MSG_ABOUT, "About...") \
STR(MSG_BACK, "Back") \
STR(MSG_SKIP, "Skip This Part") \
STR(MSG_YES, "Yes") \
STR(MSG_NO, "No") \
STR(MSG_CANCEL, "Cancel") \
STR(MSG_CONTINUE, "Continue") \
STR(MSG_PARENT, "Parent Drawer") \
STR(MSG_DRIVES, "Show Drives") \
STR(MSG_MAKEDRAWER, "Make New Drawer...") \
STR(MSG_MAKEDRAWER_TEXT, "Enter the complete path of the new drawer. An icon for it is created as well.") \
STR(MSG_CANTMAKE, "The drawer \"%s\" could not be created.") \
STR(MSG_DIRMARK, "<DRW> ") \
STR(MSG_FMT_DRAWER, "%s (drawer)") \
STR(MSG_TITLE, "%s Installation") \
STR(MSG_TITLE_PERCENT, "%s Installation (%ld%% complete)") \
STR(MSG_WORKING, "Working on installation...") \
STR(MSG_COPYING, "Copying files...") \
STR(MSG_HELP_TITLE, "Help") \
STR(MSG_ABOUT_TITLE, "About Installer") \
STR(MSG_ABOUT_TEXT, "OpenInstaller " VERSTR " (" VERDATE ")\n\nA free implementation of the Amiga Installer scripting language.\nIt uses nothing but the standard AmigaOS 3.1 libraries.\n\nDistributed under the MIT license.") \
STR(MSG_CONFIRM_TITLE, "Please confirm...") \
STR(MSG_ABORT_CONFIRM, "Are you sure you want to abort the installation?") \
STR(MSG_RANGE, "Allowed range: %ld to %ld") \
STR(MSG_WELCOME, "Welcome to the %s installation utility. Please indicate how the installation should proceed (based upon your knowledge of the Amiga computer).") \
STR(MSG_MODE, "Set Installation Mode") \
STR(MSG_NOVICE, "Novice User - All Actions Automatic") \
STR(MSG_AVERAGE, "Intermediate User - Limited Manual Control") \
STR(MSG_EXPERT, "Expert User - Must Confirm All Actions") \
STR(MSG_OPTIONS, "Installation Options") \
STR(MSG_REAL, "Install for Real") \
STR(MSG_PRETEND, "Pretend to Install") \
STR(MSG_LOGTO, "Log All Actions To") \
STR(MSG_LOG_NONE, "None") \
STR(MSG_LOG_FILE, "Log File") \
STR(MSG_LOG_PRINTER, "Printer") \
STR(MSG_DONE, "Installation complete!") \
STR(MSG_DONE_PRETEND, "This was only a pretended installation: nothing has been installed.") \
STR(MSG_DONE_DEST, "%s can be found in \"%s\".") \
STR(MSG_DONE_LOG, "The log file is \"%s\".") \
STR(MSG_ERR_TITLE, "Sorry... an error has occurred!") \
STR(MSG_ERR_LINE, "%s\n\n(line %ld of the script)") \
STR(MSG_ERR_SYNTAX, "Unable to compile the script.\n\n%s in line %ld.") \
STR(MSG_ERR_ABORTED, "Installation aborted by the user") \
STR(MSG_ABORTED_TITLE, "Installation aborted") \
STR(MSG_ERR_WINDOW, "Can't open the installer window") \
STR(MSG_ERR_NOSCRIPT, "Can't read the script \"%s\".") \
STR(MSG_ERR_USAGE, "No script given. Start Installer from the project icon of an installation script, or give the name of a script.") \
STR(MSG_ERR_UNTERMSTR, "Unterminated string") \
STR(MSG_ERR_PAREN, "Unmatched parenthesis") \
STR(MSG_ERR_EMPTY, "Empty clause") \
STR(MSG_ERR_INTFIRST, "A number cannot be the first item in a clause") \
STR(MSG_ERR_CLAUSE, "Clause expected") \
STR(MSG_ERR_DEEP, "Statements are nested too deeply") \
STR(MSG_ERR_TOOFEW, "%s: not enough arguments") \
STR(MSG_ERR_PARAMOUT, "%s: parameter outside of a statement") \
STR(MSG_ERR_NOFUNC, "%s: no such statement or function") \
STR(MSG_ERR_SELECT, "SELECT: selection value out of range") \
STR(MSG_ERR_SYMBOL, "Symbol name expected") \
STR(MSG_ERR_PATTERN, "Bad pattern \"%s\"") \
STR(MSG_ERR_DIVZERO, "Division by zero") \
STR(MSG_ERR_MISSING, "%s: parameter (%s) is missing") \
STR(MSG_ERR_COPYWHAT, "%s: one of (all), (pattern) or (choices) is needed to copy from a drawer") \
STR(MSG_ERR_COMPRESSION, "Compressed files are not supported") \
STR(MSG_ERR_REXX, "The ARexx server is not active") \
STR(MSG_ERR_READDIR, "Can't read the drawer \"%s\"") \
STR(MSG_ERR_EXAMINE, "Can't find \"%s\"") \
STR(MSG_ERR_OPEN, "Can't open file \"%s\"") \
STR(MSG_ERR_READ, "Can't read file \"%s\"") \
STR(MSG_ERR_WRITE, "Can't write file \"%s\"") \
STR(MSG_ERR_SOURCE, "%s: can't find source \"%s\"") \
STR(MSG_ERR_COPY, "%s: couldn't copy to \"%s\"") \
STR(MSG_ERR_MKDIR, "%s: couldn't create drawer \"%s\"") \
STR(MSG_ERR_ASSIGN, "Can't make assign \"%s\"") \
STR(MSG_ERR_ICON, "Can't read the icon of \"%s\"") \
STR(MSG_ASK_UNPROTECT, "The file \"%s\" is protected from being overwritten or deleted. Replace it anyway?") \
STR(MSG_COPY_CONFIRM, "%s\n\nDestination: \"%s\"\nSelect the items to copy:") \
STR(MSG_LIB_CONFIRM, "%s\n\nVersion to install: %s\nDrawer: \"%s\"\nVersion currently installed: %s") \
STR(MSG_LIB_CONFIRMNEW, "%s\n\nVersion to install: %s\nDrawer: \"%s\"\nNot currently installed.") \
STR(MSG_VER_UNKNOWN, "unknown") \
STR(MSG_MKDIR_CONFIRM, "Create the drawer \"%s\"?") \
STR(MSG_DELETE_CONFIRM, "Delete \"%s\"?") \
STR(MSG_RENAME_CONFIRM, "Rename \"%s\" to \"%s\"?") \
STR(MSG_ICON_CONFIRM, "Change the settings of the icon \"%s\"?") \
STR(MSG_TEXT_CONFIRM, "Create the text file \"%s\"?") \
STR(MSG_RUN_CONFIRM, "Run the command \"%s\"?") \
STR(MSG_STARTUP_CONFIRM, "%s\n\nThese lines will be added to \"%s\":\n\n%s") \
STR(MSG_CREATE_CONFIRM, "The drawer \"%s\" does not exist. Create it?") \
STR(MSG_NOTADRAWER, "\"%s\" is not a drawer.") \
STR(MSG_NOTAFILE, "\"%s\" is not an existing file.") \
STR(MSG_INSERT, "Please insert the disk \"%s\".") \
STR(MSG_LOG_PRETEND, "(pretend) ") \
STR(MSG_LOG_START, "*** Installation of %s started, %s mode") \
STR(MSG_LOG_END, "*** Installation finished") \
STR(MSG_LOG_ERROR, "*** Error: %s (line %ld)") \
STR(MSG_LOG_TRAPPED, "Error handled by the script: %s") \
STR(MSG_LOG_MKDIR, "Created drawer \"%s\".") \
STR(MSG_LOG_COPY, "Copied \"%s\" to \"%s\".") \
STR(MSG_LOG_NOCOPY, "Could not copy \"%s\" to \"%s\".") \
STR(MSG_LOG_LIBSKIP, "Kept \"%s\" %s, offered version is %s.") \
STR(MSG_LOG_SKIPPED, "User skipped %s: %s") \
STR(MSG_LOG_DELETE, "Deleted \"%s\".") \
STR(MSG_LOG_NODELETE, "Could not delete \"%s\".") \
STR(MSG_LOG_RENAME, "Renamed \"%s\" to \"%s\".") \
STR(MSG_LOG_NORENAME, "Could not rename \"%s\" to \"%s\".") \
STR(MSG_LOG_PROTECT, "Changed protection of \"%s\".") \
STR(MSG_LOG_STARTUP, "Changed \"%s\" for %s.") \
STR(MSG_LOG_ICON, "Changed icon of \"%s\".") \
STR(MSG_LOG_TEXT, "Created text file \"%s\".") \
STR(MSG_LOG_RUN, "Running \"%s\".") \
STR(MSG_LOG_RESULT, "Result: %ld") \
STR(MSG_LOG_ASSIGN, "Assign %s: \"%s\".") \
STR(MSG_LOG_MESSAGE, "Message: %s") \
STR(MSG_LOG_ASKNUM, "Asked \"%s\" - answer: %ld") \
STR(MSG_LOG_ASKSTR, "Asked \"%s\" - answer: \"%s\"") \
STR(MSG_HELP_MODE, "Novice User:\nEverything is done automatically. You are only asked for what cannot be decided without you, for example to insert a disk.\n\nIntermediate User:\nYou are asked about the important choices, such as where to put things.\n\nExpert User:\nYou are asked to confirm nearly every step.\n\nThe Esc key or the \"Abort Install\" button ends the installation at any time; the Help key shows help.") \
STR(MSG_HELP_OPTIONS, "Install for Real:\nFiles are copied and your system is changed as needed.\n\nPretend to Install:\nThe installation runs through all its steps without changing anything, so you can see what it would do.\n\nThe log records every action, either in a file that ends up next to the installed application or on your printer.") \
STR(MSG_HELP_ASKOPTIONS, "Select any number of the listed options. A check mark shows that an option is selected. Then choose \"Proceed\".") \
STR(MSG_HELP_ASKCHOICE, "Select one of the listed choices, then choose \"Proceed\".") \
STR(MSG_HELP_ASKNUMBER, "Enter a number and choose \"Proceed\". If an allowed range is shown, the number must lie within it.") \
STR(MSG_HELP_ASKSTRING, "Enter the requested text and choose \"Proceed\".") \
STR(MSG_HELP_ASKBOOL, "Choose one of the two answers.") \
STR(MSG_HELP_ASKDISK, "Please insert the requested disk. The installation continues by itself as soon as the disk is recognized, or when you choose \"Proceed\".") \
STR(MSG_HELP_ASKFILE, "Select a file.\n\nClick on a drawer to look inside, or on a file to select it. \"Parent Drawer\" goes back one level and \"Show Drives\" lists all disks. You can also type the name into the text field.") \
STR(MSG_HELP_ASKDIR, "Select a drawer.\n\nClick on a drawer to enter it. \"Parent Drawer\" goes back one level, \"Show Drives\" lists all disks and \"Make New Drawer\" creates a new one. You can also type the path into the text field. \"Proceed\" uses the path shown there.") \
STR(MSG_HELP_COPYLIB, "A single file is about to be installed. Its version is compared with the one already on your system, if any. Normally you should only replace a file with a newer version.") \
STR(MSG_HELP_COPYFILES, "Files are about to be copied. Click on a name to select or deselect it; only the items marked with an x are copied.") \
STR(MSG_HELP_MAKEDIR, "A new drawer is about to be created.") \
STR(MSG_HELP_STARTUP, "The application needs commands to be executed whenever your system starts. They are added to the file \"User-Startup\". Lines belonging to other applications are left alone.")

#define STR(id, text) id,
enum { STRINGS MSG_COUNT };
#undef STR
#endif
