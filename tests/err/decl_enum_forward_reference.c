/* enum tag without list before its definition (C11 6.7.2.3p3). */
enum e *p;
enum e { A };
int main(void) { return 0; }
