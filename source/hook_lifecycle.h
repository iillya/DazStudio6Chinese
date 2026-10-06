#pragma once

// Shared lifecycle policy for hooks injected into DazStudio6.
//
// 1. Wait for QApplication without touching Qt objects from DllMain.
// 2. Install hooks for objects/modules that already exist on the GUI thread.
// 3. Use Qt lifecycle events for objects created later.
namespace DazStudio6HookLifecycle {

constexpr int kApplicationWaitAttempts = 3000;
constexpr int kApplicationWaitIntervalMs = 100;

} // namespace DazStudio6HookLifecycle
