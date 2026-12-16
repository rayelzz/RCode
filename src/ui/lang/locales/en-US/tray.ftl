tray-open = Open RCode
tray-waiting = { $n ->
    [one] { $n } thread is waiting for you
   *[other] { $n } threads are waiting for you
}
tray-more = { $n } more…
tray-bots = Bots
tray-bot-next = next { $time }
tray-bot-running = running
tray-bot-paused = paused
tray-pause-all = Pause all bot schedules
tray-login = Start at login
tray-settings = Settings…
tray-quit = Quit RCode
tray-quit-title = Quit RCode?
tray-quit-bots = { $n ->
    [one] This stops { $n } bot's schedules until RCode runs again.
   *[other] This stops { $n } bots' schedules until RCode runs again.
}
tray-quit-running = { $n ->
    [one] { $n } thread is running: it is stopped.
   *[other] { $n } threads are running: they are stopped.
}
tray-quit-ok = Quit
tray-cancel = Cancel
tray-status-idle = Background: idle
tray-status-running = { $n ->
    [one] Background: { $n } thread running
   *[other] Background: { $n } threads running
}
tray-status-waiting = { $n } waiting for you
tray-lost = { $n ->
    [one] The window quit unexpectedly; { $n } task still runs in the background
   *[other] The window quit unexpectedly; { $n } tasks still run in the background
}
tray-reopen = Reopen RCode
tray-stuck = The window is not responding
tray-restart = Restart the window
