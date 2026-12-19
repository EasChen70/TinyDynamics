---
name: decision-record
description: Write or critique an entry in DECISIONS.md (Context / Decision / Alternative rejected / Consequences). Use when a change introduces an invariant, rejects an obvious alternative, changes a public API contract, or when the user asks to record or review a design decision.
---

# decision-record

DECISIONS.md is the project's memory of *why*. The `critic` agent checks changes against it,
and writing entries is how the author learns from them.

## Default flow: the user drafts, Claude critiques
1. Ask the user to draft the entry first (or to say "you draft it"). Their own draft is where the learning happens.
2. Critique it against the checklist below. Ask questions; don't rewrite.
3. Once the user agrees, append it to DECISIONS.md using [template.md](template.md).

## Checklist for a good entry
- **Context** has a concrete example with numbers (like "direction = (2, 0), wall at 3 m, hit at t = 1.5").
- **Decision** is one or two sentences and names the type or function.
- **Alternative rejected** is a real alternative someone would propose, with the specific way it fails.
- **Consequences** include the costs, not just the benefits: API breakage, what no longer compiles,
  Release vs. Debug differences, Python-side effects, and what to revisit later and when.
- The header comment at the code site points back here ("See DECISIONS.md").
