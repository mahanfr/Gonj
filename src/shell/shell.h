#ifndef SHELL_HEADER
#define SHELL_HEADER

#define SHELL_LINE_MAX 256

void Shell_Prompt(void);
// tokenizes in place and runs one command line
void Shell_Run(char* line);

#endif // !SHELL_HEADER
