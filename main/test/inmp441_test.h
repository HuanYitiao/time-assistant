#ifndef TA_INMP441_TEST_H
#define TA_INMP441_TEST_H

/**
 * Manual test: print the microphone level every second. Pressing BOOT records 5 seconds and sends
 * them over serial; run tools/record_wav.py on the computer to save them as a WAV file.
 */
void inmp441_test_run(void);

#endif
