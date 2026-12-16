#ifndef VOICE_TEST_H
#define VOICE_TEST_H

/* Starts the voice controller in its own task and returns immediately.
 * Recognized actions are only logged; replace on_action() in voice_test.c
 * (or call voice_controller_set_action_handler yourself) for real use. */
void voice_test_run(void);

#endif
