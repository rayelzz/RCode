#!/usr/bin/env python3
"""gh's stand-in for the self test FORGE: a repository with 60 open pull requests and 3 issues, kept in state.json beside
it. It answers what core/git/forge.c asks (repo view, pr|issue list|view|comment, pr diff, pr merge) and writes each
command to calls. A file named "login" beside it: not signed in (exit 4), as gh does."""
import json
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
STATE = os.path.join(HERE, "state.json")
args = sys.argv[1:]
with open(os.path.join(HERE, "calls"), "a") as f:
    f.write(json.dumps({"args": args, "prompt": os.environ.get("GH_PROMPT_DISABLED")}) + "\n")
if os.path.exists(os.path.join(HERE, "login")):
    print("To get started with GitHub CLI, please run:  gh auth login", file=sys.stderr)
    sys.exit(4)


def check(name, conclusion, status="COMPLETED"):
    return {"__typename": "CheckRun", "name": name, "workflowName": "CI", "status": status, "conclusion": conclusion, "detailsUrl": "https://example.invalid/" + name}


def pull(n):
    bad = n % 5 == 0
    checks = [check("build", "SUCCESS"), check("unit tests", "FAILURE" if bad else "SUCCESS"), check("docs", "SKIPPED")]
    if n % 7 == 4:
        checks.append(check("deploy preview", "", "IN_PROGRESS"))
    return {
        "number": n, "title": "Pull request %d: %s" % (n, "a long title that says what it changes and why, in full detail" if n % 3 else "修复列表滚动"),
        "author": {"login": "octo-%d" % (n % 4)}, "state": "OPEN", "isDraft": n % 11 == 0, "createdAt": "2026-12-01T08:00:00Z",
        "updatedAt": "2026-12-%02dT08:00:00Z" % (1 + n % 20), "headRefName": "feature/%d" % n, "headRefOid": "%040x" % n, "baseRefName": "main",
        "url": "https://example.invalid/pull/%d" % n, "reviewDecision": ["", "APPROVED", "CHANGES_REQUESTED", "REVIEW_REQUIRED"][n % 4],
        "labels": [{"name": "bug", "color": "d73a4a"}, {"name": "good first issue", "color": "7057ff"}], "additions": 12 * n, "deletions": n, "changedFiles": 3,
        "mergeable": "MERGEABLE", "mergeStateStatus": "UNSTABLE" if bad else "CLEAN", "statusCheckRollup": checks,
        "files": [{"path": "src/f%d.c" % i, "additions": 4, "deletions": 1} for i in range(3)],
        "body": "## What\n\nFixes the thing in `code`.\n\n- one\n- two\n\n```c\nint main(void) { return 0; }\n```\n<!-- hidden -->\n[a link](https://example.invalid/)",
        "comments": [{"author": {"login": "octo-%d" % (i % 3)}, "createdAt": "2026-12-02T%02d:%02d:00Z" % (i // 60, i % 60),
                      "body": "Comment %d\n\n%s" % (i, "A line of what someone thinks of it. " * (1 + i % 9))} for i in range(40 if bad else 2)],
        "reviews": [{"author": {"login": "octo-9"}, "submittedAt": "2026-12-03T00:00:00Z", "state": "CHANGES_REQUESTED", "body": ""}] if bad else [],
    }


def issue(n):
    return {"number": n, "title": "Issue %d" % n, "author": {"login": "someone"}, "state": "OPEN", "createdAt": "2026-12-01T08:00:00Z",
            "updatedAt": "2026-12-05T08:00:00Z", "url": "https://example.invalid/issues/%d" % n, "body": "", "labels": [], "comments": []}


if os.path.exists(STATE):
    state = json.load(open(STATE))
else:
    state = {"pr": {str(n): pull(n) for n in range(1, 61)}, "issue": {str(n): issue(n) for n in range(101, 104)}}


def save():
    with open(STATE + ".new", "w") as f:
        json.dump(state, f)
    os.replace(STATE + ".new", STATE)


def option(name, default=None):
    return args[args.index(name) + 1] if name in args else default


def only(o):
    return {k: o.get(k) for k in option("--json").split(",") if k in o}


kind, what = args[0], args[1]
if (kind, what) == ("repo", "view"):
    print(json.dumps({"nameWithOwner": "octo/demo", "url": "https://example.invalid/octo/demo", "mergeCommitAllowed": True, "squashMergeAllowed": True, "rebaseMergeAllowed": False,
                      "viewerPermission": "WRITE", "viewerDefaultMergeMethod": "SQUASH", "hasIssuesEnabled": True}))
elif what == "list":
    closed, words = option("--state") == "closed", (option("--search") or "").lower()
    rows = [o for _, o in sorted(state[kind].items(), key=lambda kv: -int(kv[0])) if (o["state"] != "OPEN") == closed and words in o["title"].lower()]
    print(json.dumps([only(o) for o in rows[:int(option("--limit"))]]))
elif args[2] not in state[kind]:
    sys.exit("GraphQL: Could not resolve to a PullRequest with the number of %s." % args[2])
elif what == "view":
    o = state[kind][args[2]]
    print(o["state"] if option("--jq") else json.dumps(only(o)))
elif what == "diff":
    for i in range(3):
        print("diff --git a/src/f%d.c b/src/f%d.c\nindex 1..2 100644\n--- a/src/f%d.c\n+++ b/src/f%d.c\n@@ -1,3 +1,42 @@" % (i, i, i, i))
        print("\n".join("+int added_%d(void);" % k for k in range(40)) + "\n-int gone;\n context")
elif what == "comment":
    text = open(option("--body-file")).read()
    if "refuse" in text:
        sys.exit("GraphQL: Unable to create comment because issue is locked.")
    state[kind][args[2]]["comments"].append({"author": {"login": "me"}, "createdAt": "2026-12-20T00:00:00Z", "body": text})
    save()
    print("https://example.invalid/comment")
elif what == "merge":
    o = state[kind][args[2]]
    if option("--match-head-commit") != o["headRefOid"]:
        sys.exit("GraphQL: Head branch was modified. Review and try the merge again. (mergePullRequest)")
    o["state"] = "MERGED"
    save()
