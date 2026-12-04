// Réplica mínima de StateMachineLib (Luis Llamas) para simulación.
#pragma once
#include "Arduino.h"
class StateMachine {
  struct T { int from, to; bool (*cond)(); } t[32];
  int n = 0, cur = 0;
  void (*onEnter[16])() = {nullptr};
  void (*onLeave[16])() = {nullptr};
 public:
  StateMachine(int, int) {}
  void AddTransition(int a, int b, bool (*c)()) { t[n++] = {a, b, c}; }
  void SetOnEntering(int s, void (*f)()) { onEnter[s] = f; }
  void SetOnLeaving(int s, void (*f)()) { onLeave[s] = f; }
  int GetState() { return cur; }
  void SetState(int s, bool leave, bool enter) {
    if (leave && onLeave[cur]) onLeave[cur]();
    cur = s;
    if (enter && onEnter[s]) onEnter[s]();
  }
  int Update() {
    for (int i = 0; i < n; i++)
      if (t[i].from == cur && t[i].cond()) { SetState(t[i].to, true, true); return cur; }
    return -1;
  }
};
