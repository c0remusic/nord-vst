# Issue tracker: Local Markdown

Issues and specs (you may know a spec as a PRD) for this repo live as markdown files in `.scratch/`.

This repo has no git remote, so GitHub and GitLab are not options here. The
wayfinder map written on 2026-08-13 already follows these conventions.

## Conventions

- One feature per directory: `.scratch/<feature-slug>/`
- The spec is `.scratch/<feature-slug>/spec.md`
- Implementation issues are one file per ticket at `.scratch/<feature-slug>/issues/<NN>-<slug>.md`, numbered from `01` — never a single combined tickets file
- Triage state is recorded as a `Status:` line near the top of each issue file (see `triage-labels.md` for the role strings)
- Comments and conversation history append to the bottom of the file under a `## Comments` heading

## When a skill says "publish to the issue tracker"

Create a new file under `.scratch/<feature-slug>/` (creating the directory if needed).

## When a skill says "fetch the relevant ticket"

Read the file at the referenced path. The user will normally pass the path or the issue number directly.

## Wayfinding operations

Used by `/wayfinder`. The **map** is a file with one **child** file per ticket.

- **Map**: `.scratch/<effort>/map.md` — the Notes / Decisions-so-far / Fog body.
- **Child ticket**: `.scratch/<effort>/issues/NN-<slug>.md`, numbered from `01`, with the question in the body. A `Type:` line records the ticket type (`research`/`prototype`/`grilling`/`task`); a `Status:` line records `claimed`/`resolved`.
- **Blocking**: a `Blocked by: NN, NN` line near the top. A ticket is unblocked when every file it lists is `resolved`.
- **Frontier**: scan `.scratch/<effort>/issues/` for files that are open, unblocked, and unclaimed; first by number wins.
- **Claim**: set `Status: claimed` and save before any work.
- **Resolve**: append the answer under an `## Answer` heading, set `Status: resolved`, then append a context pointer (gist + link) to the map's Decisions-so-far in `map.md`.

### Live efforts

- `.scratch/nord-plugin/` — the Nord workflow plugin map, nine tickets.
- `.scratch/ns4p-import/` — import of Stage programs and presets, five tickets.
- `.scratch/synth-analog/` — the Stage 4 ANALOG engine, charted 2026-11-29; plan complete.
- `.scratch/two-pianos/` — PIANO A and B, a piano each, five tickets (2026-12-16).
- `.scratch/analog-port/` — the ANALOG port, 15 implementation tickets cut from that plan (2026-11-29).
- `.scratch/wave2-port/` — the Nord Wave 2's extra synth functions, charted 2026-12-02.
- `.scratch/patch-nav/` — patch menus, navigation and the patch folder; spec and ten tickets (2026-12-13).
