## The Git view and the diff tab (views/gitview.c)

git-message-placeholder = Commit message ({ $keys } to commit)
git-amend = Amend the last commit
git-amend-button = Amend
git-commit-files = Commit { $n ->
    [one] { $n } file
   *[other] { $n } files
}
git-commit-push = Commit and Push
git-push = Push
git-tick-all = Tick every file
git-untick-all = Untick every file
git-what-to-show = What to show
git-file-list = File list
git-file-tree = File tree
git-working-tree = Working tree
git-changed-in-turn = Changed in turn { $n }
git-review-summary = Turn { $turn } changed { $files ->
    [one] { $files } file
   *[other] { $files } files
}
git-review-undo = Undo this turn
git-review-apply-tip = Its changes, uncommitted, into the project's own folder
git-review-undo-tip = Files and conversation back to before this turn
git-review-continue = Continue
git-review-continue-tip = Back to the thread, to tell the agent what next
git-current = Current
git-clean-repos = Repositories without changes
git-worktrees = Worktrees
git-main-worktree = Main worktree
git-ahead = { $n } ahead
git-select-thread = Select a thread to see its changes.
git-turn-no-files = This turn changed no files.
git-nothing = Nothing to commit.
git-untracked = Untracked files
git-unstage = Unstage
git-stage = Stage
git-clean-title-turn = This turn changed no files
git-clean-title = Working tree is clean
git-clean-desc = Files the agent changes show up in the Git view.
git-staged = Staged
git-not-staged = Not staged
git-staged-n = Staged { $n }
git-not-staged-n = Not staged { $n }
git-all-staged = All staged
git-index = Staging area
git-stage-all = Stage All
git-unstage-all = Unstage All
git-stage-all-tip = Stage every change in this file. Point at a change in the diff to stage only that one.
git-unstage-all-tip = Take every change in this file out of the staging area. Point at a change in the diff to unstage only that one.
git-open-file = Open the file
git-prev-change = Previous change
git-next-change = Next change
git-prev-file = Previous file
git-next-file = Next file
git-side-by-side = Side by side
git-inline = Inline
git-new-file = (new file)
git-deleted = (deleted)
git-before-turn = Before the turn
git-after-turn = After the turn
git-write-message = Write it with AI
git-open-pr = Open a pull request…
git-fix-with-agent = Ask the agent to fix it
git-fix-prompt = The commit failed with the output below. Fix what made it fail, but do not commit and do not bypass the hooks.
git-dismiss = Dismiss
git-cancel = Cancel
git-merged = merged
git-worktree-external = external
git-worktree-open = Open
git-worktree-open-thread = Open its thread
git-worktree-new-thread = New thread in this worktree
git-worktree-delete = Delete with its thread…
git-worktrees-more = { $n } more worktrees
git-review-problems = { $n ->
    [one] 1 new problem
   *[other] { $n } new problems
}
git-review-fix = Let the agent fix
git-review-fix-tip = Put the problems this turn brought in the composer, to send to the agent
git-review-fix-head = The last turn left these problems in the files it changed. Fix them:
conflict-title = Conflicts in { $file }
conflict-desc = Each place where both sides changed the file. Keep one side or both; once none is left, the file is staged as resolved.
conflict-none-left = No conflicts are left: the file is staged as resolved.
conflict-at-line = At line { $line }
conflict-ours = Yours (current)
conflict-theirs = Theirs (incoming)
conflict-empty-side = (nothing)
conflict-take-ours = Keep yours
conflict-take-theirs = Keep theirs
conflict-take-both = Keep both
conflict-to-agent = Let the agent resolve them
conflict-agent-message = Resolve the merge conflicts in { $file }: keep what both sides meant, remove the conflict markers, and make sure it still builds.
conflict-close = Close
branch-history = History…
history-title = Recent commits
history-commit-title = Commit { $id }
history-none = No commits yet.
history-stashes = Stashes
history-stash-push = Stash changes
history-stash-none = No stashes.
history-stash-apply = Apply
history-stash-pop = Pop
history-stash-drop = Drop
history-stash-drop-sure = Drop it?
history-stash-title = Stash { $id }
history-show = Show
history-back = Back to the list

# Pull requests and issues (views/forge.c)
forge-title = Pull requests and issues
forge-pr-n = PR #{ $n }
forge-issue-n = Issue #{ $n }
forge-prs = Pull requests
forge-issues = Issues
forge-open = Open
forge-closed = Closed
forge-search = Search, then press Return
forge-failed = GitHub's content could not be read
forge-stale = Refreshing failed, this is what was there before: { $why }
forge-retry = Retry
forge-retrying = Trying again
forge-none-prs = No pull requests
forge-none-issues = No issues
forge-none-open = This repository has none open.
forge-none-closed = This repository has none closed.
forge-none-found = Nothing matches “{ $words }”.
forge-more = Only the { $n } most recent are shown. Search for older ones.
forge-back = Back to the list
forge-on-github = Open on GitHub
forge-state-open = Open
forge-state-draft = Draft
forge-state-merged = Merged
forge-state-closed = Closed
forge-approved = Approved
forge-changes-asked = Changes requested
forge-review-needed = Review required
forge-reviewed = Reviewed
forge-dismissed = Review dismissed
forge-review-lines = See the remarks on the code on GitHub.
forge-by = Opened by { $who }
forge-branches = { $head } → { $base }
forge-size = { $files ->
    [one] { $files } file
   *[other] { $files } files
  }, +{ $added } −{ $removed }
forge-talk = Conversation
forge-checks = Checks
forge-checks-bad = Checks: { $n } failed
forge-checks-wait = Checks: { $n } running
forge-diff = Changes
forge-n-failed = { $n } failed
forge-n-waiting = { $n } running
forge-n-passed = { $n } passed
forge-n-skipped = { $n } skipped
forge-check-passed = Checks passed
forge-no-checks = This pull request has no checks
forge-no-body = No description.
forge-cut-notes = See the { $n } older comments on GitHub.
forge-cut-checks = { $n } more checks are not listed: see them on GitHub.
forge-comment-hint = Write a comment, Markdown works
forge-comment = Comment
forge-merge = Merge…
forge-merge-title = Merge pull request #{ $n }
forge-merge-into = Merges { $head } into { $base } on GitHub. Local files and branches stay as they are.
forge-merge-now = Merge
forge-merge-anyway = Merge anyway
forge-method-merge = Merge commit
forge-method-squash = Squash
forge-method-rebase = Rebase
forge-merge-failing = { $n ->
    [one] { $n } check failed.
   *[other] { $n } checks failed.
  }
forge-merge-waiting = { $n ->
    [one] { $n } check is still running.
   *[other] { $n } checks are still running.
  }
forge-merge-changes = A reviewer asked for changes.
forge-can = Ready to merge
forge-can-bad = Can be merged, but checks failed
forge-conflict = It conflicts with { $base }: resolve that before merging.
forge-blocked = The repository's rules do not allow merging yet. A review or a required check may be missing.
forge-behind = It needs the new commits of { $base } first.
forge-deciding = GitHub is working out whether it can be merged.
forge-is-draft = Still a draft: mark it ready for review on GitHub before merging.
forge-no-diff = No changes to show.
forge-diff-cut = The changes are large: only the first part is shown.
forge-file-n = { $n }/{ $all }
forge-file-prev = Previous file
forge-file-next = Next file
forge-check-failed = Failed
forge-check-waiting = Running
forge-check-ok = Passed
forge-check-skipped = Skipped
