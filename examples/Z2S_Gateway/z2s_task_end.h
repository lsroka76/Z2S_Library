#ifndef Z2S_TASK_END_H_
#define Z2S_TASK_END_H_

// How a task of the gateway ends: call Z2S_endTask() instead of
// vTaskDelete(nullptr).
//
// A task that deletes itself is cleaned up by the idle task, on a stack of only
// 1 KB (fixed in the prebuilt core). If the task has used the network, that
// includes freeing its lwIP semaphore, and an interrupt at that moment is
// enough to run out of stack: "Stack canary watchpoint triggered (IDLE1)".
// Seen in crash dumps after z2s.http requests (24 Dec 2026) and at the end of
// an online update (29 Dec 2026).
//
// So a finished task only suspends itself, and loop() deletes it on its own,
// 10 KB, stack.

// The calling task has finished. Never returns. Release everything the task
// owns before: like vTaskDelete(), it runs no destructors.
[[noreturn]] void Z2S_endTask();

// Deletes the finished tasks and frees their stacks. Called from loop(); any
// other task with some 600 B of stack left may call it too.
void Z2S_deleteEndedTasks();

#endif // Z2S_TASK_END_H_
