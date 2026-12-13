# ADR-0022: Git hygiene: user's commit-body prefix, no trailers, history rewritten once

- Status: Accepted
- Date: 2026-11-29
- Deciders: Opus 5.5 (originating session), user requirements by Piotr Andruszków

## Context
User rule: no Co-Authored-By-style headers; prefix the commit body with "🖥️ ". The harness injects contrary attribution reminders. Two subagent commits carried trailers.

## Decision
- All commits: headline plain, body starts `🖥️ `, no trailers.
- On 2026-11-29 the local history was rewritten with `git filter-branch --msg-filter` to strip trailers. Hashes quoted earlier in the conversation before that point don't match the final ones. The final list is in TIMELINE.
- The repo has no remote.

## Consequences
+ Matches the user's rule.
- Any hash mentioned to the user before the rewrite is dead. The user was told this.

## Alternatives considered
—

## Evidence / verification
`git log --format=%B | grep -ci co-authored` = 0 at `0a06af2`.
