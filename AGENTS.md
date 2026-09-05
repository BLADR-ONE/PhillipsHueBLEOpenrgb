# Project-Local Delegation Reliability

## Delegation Problem Recording

Agents working in this repository **must** record delegation and workhorse-handoff
problems in `ACTIVE_DELEGATION_PROBLEMS.md`. Log entries are required for:

- Empty task results (no usable output, evidence, or handoff returned).
- Failed evidence collection (tools fail to produce or deliver required output).
- Repeated retries of the same task due to prior failures.

Each entry **must** include:

- **Impact** — how the problem affected progress, decisions, or downstream work.
- **Proposed fix** — concrete steps to prevent recurrence.

## Prohibited Content

Do **not** record the following in `ACTIVE_DELEGATION_PROBLEMS.md`:

- Credentials, tokens, secrets, or keys.
- Personal data of any kind.
- Bluetooth or MAC addresses.
- Unrelated project defects, code bugs, or feature requests.

This file governs delegation reliability only. Do not duplicate the global
delegation policy found in the boss's configuration.
