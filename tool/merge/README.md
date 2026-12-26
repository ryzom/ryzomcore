# core4 / atys merge playbook

How to bring the next batch of changes from `core4` or from the atys branches
into the shared merge branch without losing the clean diff again.

Everything here was used to build `feature/core4-atys` (atys-live + core4,
October 2026) and the three downstream merge branches on top of it:
`feature/core4-rendor` (plus `main/rendor-staging`), `feature/core4-gingo`
(plus `main/gingo-test`) and `feature/core4-yubo` (plus `main/yubo-dev`).
The scripts need Python 3 only; `gen_db.py` additionally needs `lxml`.

A full round ("follow the playbook") is, for `feature/core4-atys`: bring
`main/atys-live` in (3b), then core4 (3a); then for rendor, gingo and yubo
in that order: bring the branch's own atys line in (3b), then
`feature/core4-atys` (3c). A side with nothing new is skipped and named in
the commit message of the step that did run.

Since December 2026 `main/atys-live` and `main/rendor-staging` contain
their merge branches (the game's team merged `feature/core4-rendor` on
2026-12-11 and works on top of it), so they are formatted like core4.
Bringing such a line in is a fast-forward of the merge branch to it, and
every step on it is a plain git merge, resolved from git's own conflict
markers: none of the formatting scripts is needed. The token applier of 3b
is only for an atys line that has not merged its merge branch yet. Check
which case a line is in before every round:

```sh
git merge-base --is-ancestor feature/core4-atys <remote>/main/atys-live && echo "contains the merge branch"
```

The atys lines live on gitlab.com/ryzom/ryzom-core; the `main/*` branches on
GitHub are old copies. Fetch both and take the newer before a round.

## 1. The rules the branch is built on

* **core4 is authoritative for the shape of the code.** Formatting, file
  layout, refactorings, the CMake pipeline and CI, generated-file generators,
  tool names. A core4 change to a shared file must apply with a plain
  three-way merge, so the merge branch never carries another formatting of a
  core4 file.
* **atys is authoritative for what the game is.** Protocol, database layout,
  item and inventory formats, sheet formats, UI XML and Lua content, server
  gameplay, `web/`, `ryzom/server/www`, `README.md`. Those stay atys even when
  core4 has something newer, until atys decides to take the protocol step.
* **Data files take atys content in core4 formatting.** UI XML, Lua, config
  and translation-like files: the lines are what atys ships, the indentation,
  wrapping and line endings are core4's.
* **No autoformatting, ever.** Not on the branch, not on either parent. Hand
  alignment of comments and declarations is meaningful in this tree.
  Formatting is only ever applied to scratch copies as a measuring
  instrument (see `tokdiff.py`).
* **Generated files are regenerated, not merged.** CDB bank accessors
  (`database_plr/guild/outpost.{h,cpp}`) come from `gen_db.py`, module
  interfaces (`*_itf.{h,cpp}`) from `generate_module_interface.xslt`. A merge
  conflict in one of them means: merge the XML, regenerate, re-apply
  `NL_OVERRIDE`/`nullptr` with `tokapply.retidy()` (see `merge_step.py`).

### Things core4 has that are deliberately not in the branch

| core4 change | why it stays out | where the line is drawn |
|---|---|---|
| CDB nullable leaves and PACKED-from-4-bits (`6dfff8358`) | database stream format | `cdb_leaf`, `database.xml`, generated banks stay atys |
| client-tick position checks, rubber banding fix (`4407fc297`) | `POSITION` message format | `msg.xml`, `msg_client_server.h`, GPMS check stay atys |
| `MAX_OTHER_PET = 0`, pet inventory transactions (`4924b3563`) | inventory layout | `inventories.h`, `item_type`, pet DB branches stay atys |
| `CHARAC_BUFFS`, `ACCESS` inventory fields, `_DisplayItemQuality` (`24ceb5df0`, `d512d10f1`) | inventory sync format | atys inventory sync, guild chests, exchange slots |
| `LOCK`/`WRITE` message removal, exchange `ADD` format | client messages | `msg.xml` is atys |
| Lua ucstring API removal (`d11936a03`) | atys Lua scripts still use it | `RYZOM_LUA_UCSTRING` stays defined; its ucstring objects hold UTF-8, so the switch converts nothing |
| `web/` rewrite, core4 `README.md`, BuildInfo | atys-owned, expected to diverge | whole trees |

### The inventory refactoring: three of these rows as one protocol step

The rows on nullable leaves and PACKED, on `CHARAC_BUFFS` and `ACCESS`, and
on the `LOCK` and `WRITE` messages are taken by the game as one changeset,
the branch `feature/atys-inventory-refactoring` (built on `main/atys-live`,
December 2026, proposed to `main/rendor-staging`). It brings the item
object and its counted pointer, the slot format, the item icons drawn from
the slot instead of an item info request per item, `ITEM:LOCK` and
`ITEM:WRITE`, item info texts as UTF-8, and the nullable leaves. A game
line that has it no longer keeps those three rows.

core4 carries the same text, with what is the game's own under
`RYZOM_FORGE`: the slot properties after core4's sixteen (the bricks drawn
on an enchanted item, the item id), the wider best stat and property
number, the game's item members and stacking rules, its text window rules,
the phrase's icon index. core4's own protocol, `msg.xml`, `database.xml`,
`local_database.xml` and generated accessors did not change for it.

* **Order.** A game line takes the changeset first and core4 after it, or
  both in one step, never core4 alone: from `7f76436a5c` on, core4's code
  under `RYZOM_FORGE` is the slot format of the changeset, and merged into
  a line that still has the old `database.xml` it gives a server and a
  client that stop at start-up on the item leaves (the checks
  `INVENTORIES::checkItemSlotLeaves` and
  `CInventoryManager::checkItemSlotProperties` exist for that).
* **The three XML files are the game's.** `msg.xml`, `database.xml` and
  `local_database.xml` cannot be guarded. In the item branches the game's
  files have core4's leaf lines verbatim and in core4's order, then one
  block of the game's leaves after `INFO_VERSION`: a change of core4's
  lines merges, a change of the block is the game's.
* **The record of the deployed protocol** (`deployed_signature` in
  `msg.xml` and `database.xml`) is gone from the game's files with the
  changeset; `msg_xml_streams.test.cpp` has a `RYZOM_FORGE` branch for a
  tree without it.
* **What the changeset needs from the game's data**, which this repository
  does not hold: the phrase `ITEM_LOCK_IN_EXCHANGE`.

### Things atys has that core4 does not want upstream

PACS stairs trigger hack, `UInstance` null guards and the other crash
mitigations around Lua-placed objects, memcached command channel
(`WITH_MEMCACHED`), Breakpad handler (`WITH_BREAKPAD`), the `logs/`,
`docs/`, `macosx-build/`, `win-build/` directories. They live on the branch
because atys needs them; they are not candidates for `core4`.

## 2. Lineage you need before every step

The branch alternates checkpoint merges from each side. Every step needs the
**previous checkpoint of the same side**, because that is the base against
which conflicts are judged (what did *this side* actually change since it was
last merged). Find them with:

```sh
git log --first-parent --merges --format='%h %ad %s' --date=short feature/core4-atys | head
```

The commit subjects are `Merge core4 <sha> (<date>) into feature/core4-atys`,
`Merge atys main/<branch> <sha> (<date>) into ...` and, on the downstream
branches, `Merge feature/core4-atys <sha> (<date>) into feature/core4-<x>`,
so the last merged checkpoint of each side can be read straight off. Keep
that convention.

History facts that stay fixed: the last commit atys-live shares with core4
is `d8deff3f2` (October 2021). atys branch roles (their `BuildInfo.cmake`):
`main/atys-live` = live, fed by `main/rendor-staging`; `main/gingo-test` =
test; `main/yubo-dev` = dev, which also contains the hurried
`feature/atys-core-merge` attempt that must **not** be merged (take its
content through gingo/live instead, or cherry-pick).

## 3. One step, from either side

Work in a dedicated worktree so the main checkout and its build dir stay
usable:

```sh
git worktree add ../wt_merge feature/core4-atys
T=tool/merge          # scripts, from any checkout of core4 or the branch
```

### 3a. Merging a core4 checkpoint

Pick a checkpoint: a tagged release, a PR merge, or the tip. Big mechanical
passes (NL_OVERRIDE, clang-tidy, header updates) get a step of their own.

The branch already has core4's formatting, so a core4 step is a plain
merge, resolved by hand from git's conflict markers, keeping core4's shape
and atys's behaviour:

```sh
git merge --no-commit --no-ff -X renormalize <core4-commit>
```

A conflicted function that atys never touched (`diff -w` of its text
between the previous core4 checkpoint and the branch is empty) is taken
from core4 verbatim, not merged line by line. The applier is not used on
this leg any more: `merge_step.py --side=core4` (`tokapply.py --verbatim`)
left half-applied hunks on the October 2026 steps that git's own markers
never produce (a stray `#if`, the head of a new function pasted into the
atys function next to it, a command atys had removed pasted back with the
tail of another one) and kept the old indentation of moved blocks, and
finding those cost more than the conflicts it resolved.

Policy for core4 steps:

* take core4's build files, CI, generators and tool layout outright
  (`git checkout --theirs` is usually right for `CMakeLists.txt`,
  `CMakeModules/`, `.github/`, `tool/`);
* keep `web/`, `README.md` ours (`git checkout --ours`);
* for the protocol table above, keep ours and re-check that the core4
  change did not sneak in through an auto-merged neighbour file;
* if core4 regenerated `database_*.{h,cpp}` or an `_itf` pair, rerun
  `gen_db.py` / the XSLT on the merged XML instead of merging the output;
* after an NL_OVERRIDE-style pass, add `NL_OVERRIDE` to the atys-only
  declarations as well, so the next core4 step does not conflict on them
  again (`override_skips.py` did that from an applier report).

Once everything is staged, before the commit:

```sh
python $T/check_core4_step.py ../wt_merge <previous core4 checkpoint> <core4-commit>
python $T/residual_diff.py ../wt_merge <previous core4 checkpoint> <core4-commit> \
       <branch tip before the merge> out_stepN
```

`check_core4_step.py` lists every line core4 added that the merged tree
lacks (a dropped hunk, or a feature the branch deliberately lacks because
atys removed it: name those in the commit message) or has with another
indentation (take core4's text for that block). `residual_diff.py` writes,
per file, how the branch's difference from core4 changed in the step, which
is the hand resolution and nothing else: read it. Then build.

### 3b. Merging an atys checkpoint

Pick the atys commit (a live deploy tag, or the tip of `main/atys-live`,
`main/gingo-test`).

**A line that contains its merge branch** (formatted like core4):

```sh
git merge --ff-only <remote>/main/atys-live        # nothing of ours on the branch since their merge
git merge --no-commit --no-ff -X renormalize <remote>/main/gingo-test   # otherwise
```

A fast-forward needs no commit; name the tip in the message of the next
step. After a plain merge, resolve from the markers by the policy below.
The rest of this section does not apply.

**A line that is not formatted like core4** (it never merged its merge
branch): the token applier. `--base` is the previous atys checkpoint
already in the branch, `--ref` the current core4 checkpoint.

```sh
python $T/merge_step.py ../wt_merge origin/main/atys-live --side=atys \
       --base=<previous atys checkpoint> --ref=core4 --tag=stepN --restore-ws
```

`--side=atys` runs `tokapply.py --mech`: the atys change is applied on top
of the branch's text, re-wrapped into the branch's formatting, with
`NL_OVERRIDE` and `nullptr` differences folded (atys code never has them,
the branch always does). `--restore-ws` then undoes what the plain git
auto-merge took from atys that is whitespace only: files token-identical to
HEAD go back to HEAD, pure-whitespace hunks in mixed files are dropped.

Policy for atys steps:

* `web/`, `ryzom/server/www`, `README.md`, `logs/`, `docs/`: theirs;
* build files: if atys added a source file or a link dependency, add it in
  core4's CMake style (target-based, `NL_TARGET_*`); never take atys's
  `WITH_RYZOM_GAMESHARE` / `BuildInfo` / `WITH_SERVER_TOOLS` plumbing or
  the `user_agent.cpp` build-info line;
* if atys edited a generated file by hand, port the edit to the XML and
  regenerate;
* if atys copied a partial core4 feature by hand, the branch keeps the real
  core4 version; `tokapply --ref` marks such clusters `REF-HAS`;
* if atys reformatted a core4 file (clang-format, re-indent, EOL), nothing
  of that is taken; the content part, if any, comes through the applier;
* new atys directories are carried as-is and listed in the commit message.

### 3c. Merging feature/core4-atys into rendor, gingo or yubo

The downstream branches carry core4's formatting through
`feature/core4-atys`, so this leg is a plain merge like 3a, with
`feature/core4-atys` in the place of core4 and no applier:

```sh
git merge --no-commit --no-ff -X renormalize feature/core4-atys
```

Conflicts can only sit where that branch's own atys line (`main/gingo-test`,
`main/yubo-dev`, `main/rendor-staging`) changed the same code; resolve them
from the markers, keeping what the step on `feature/core4-atys` decided and
the downstream content around it. Policy files are already right on both
sides. gingo-only C++ that uses the Lua ucstring API (`pop`/`push` of a
ucstring, `*AsUtf16`) is adapted the way `feature/core4-atys` adapted its
own callers. Before the commit:

```sh
python $T/check_core4_step.py ../wt_rendor <previous core4-atys checkpoint> feature/core4-atys
```

and `git diff feature/core4-atys feature/core4-<x> --stat` must still read as
that atys line's extra content on top of `feature/core4-atys`. When the
branch's own atys line also moved, do that step with 3b: first, as a
fast-forward, when the line contains the merge branch; else afterwards,
with the token applier, `--base` its previous checkpoint and
`--ref=feature/core4-atys`.

### 3d. Finishing the step

1. Atys step: open `stepN.apply`. Every `HAND` file: look at the `SKIP`
   lines (`A a1-a2 B b1-b2` are line ranges in stage 2 and stage 3), edit
   the worktree file, `git add`. Core4 and downstream steps: resolve the
   conflict markers.
   One-sided conflicts (`DU`/`UD`): decide whether the deletion or the edit
   wins by the rules above.
2. Go through the `POLICY-SENSITIVE` list even though git merged them
   cleanly.
3. `git add` the files the applier resolved, `git diff --cached --stat`
   against HEAD and sanity-check the areas touched.
4. Build the uncommitted merge, client and services. The branch is kept
   building on MSVC 2022 with `-DWITH_MONGODB=OFF
   -DWITH_PATCHMAN_SERVICE=OFF`; atys Linux server builds additionally use
   `-DWITH_BREAKPAD=ON -DWITH_MEMCACHED=ON`. A build break is a fault of
   the resolution and is repaired inside the merge commit. A plain merge
   that reports no conflict is not proof of anything: where both sides
   added the same fix at different lines git keeps both (a function
   defined twice, a block that runs twice), and where one side changed a
   function's arguments the other side's callers merge in unchanged.
5. Commit with the subject convention of section 2, listing the hand
   decisions in the body.
6. Verify the invariant: `git diff core4 feature/core4-atys --stat` must
   look like "atys content on core4", not like a reformat. The report
   tooling below makes this reviewable.

## 4. Checking the result

```sh
python $T/report/diffreport.py . core4 feature/core4-atys core4.json --jobs=6
python $T/report/render_report.py core4.json my_annot.py out_core4 --no-addrem
python $T/report/diffreport.py . origin/main/atys-live feature/core4-atys atys.json --jobs=6
python $T/report/render_report.py atys.json my_annot.py out_atys --compact
```

`diffreport.py` diffs two revisions on tokens: whitespace, wrapping and line
endings vanish, hunks that are only `NL_OVERRIDE`, `NULL/0 -> nullptr`,
copyright years or integer casts are counted per file instead of shown, and
whole-file adds/removes are one line each. `render_report.py` turns that into
a browsable HTML page; `--compact` hides every formatting-only or
mechanical-only file. `annot_example.py` is the annotation module of the
October 2026 atys report; copy it and rewrite `TITLE`, `SUBTITLE`, `INTRO`
and `NOTES`. Each takes about ten minutes on the full tree.

Single files: `tokdiff.py A B [--ref=C]` prints the content hunks with the
original line ranges of both files, so a hunk can be hand-applied.

## 5. Script reference

| script | job |
|---|---|
| `merge_step.py` | one atys checkpoint merge: git merge, conflict triage, applier over all conflicts, policy list, whitespace clean-up (`--side=core4` is retired, see 3a) |
| `check_core4_step.py WT BASE TIP` | after a core4 step: core4's added lines that the merged tree lacks or has with another indentation |
| `residual_diff.py WT BASE TIP PRE OUTDIR` | after a core4 step: per file, how the branch's difference from core4 changed, i.e. the hand resolution |
| `tokapply.py A B --base=BASE [--ref=REF] --out=F [--mech\|--verbatim]` | three-way, formatting-immune application of B's changes onto A; the core of every step |
| `tokdiff.py A B` | content diff on tokens, with original line numbers |
| `ws_restore.py WT [--lines] --apply files` | undo whitespace-only hunks the index took over HEAD |
| `remerge_files.py WT BASE THEIRS files` | reset files to git's plain three-way result (after a wrong hand edit) |
| `override_skips.py WT report --apply` | add `NL_OVERRIDE` to atys-only declarations after a core4 override pass |
| `gen_db.py REPO OUTDIR` | regenerate the server CDB bank accessors from `database.xml` |
| `report/diffreport.py`, `report/render_report.py` | the review reports |

`tokapply` prints one summary line (`clusters= apply= keep= skipped=
unexpected-residual=`) and exits non-zero when anything was skipped.
`apply` = only B changed that spot, B's change applied; `keep` = only A
changed it (or B merely reformatted it), A kept; `SKIP both-changed` = hand
work; `UNEXPECTED` = after applying, A still differs from B somewhere outside
the kept clusters, usually a token the tokenizer treats differently
(string literal spanning lines, `#include` reorder); look at it.

## 6. After atys has merged the branch

`main/rendor-staging` and `main/atys-live` have contained their merge
branches since December 2026, so they are plain downstreams: a core4
change merges into them with `git merge core4` and no applier, as long as
the rules of section 1 keep holding on the atys side. The atys-side
scripts of this playbook (`merge_step.py`, `tokapply.py`, `ws_restore.py`)
are only needed for a line that has not merged its branch yet
(`main/gingo-test` and `main/yubo-dev` at the time of writing, until the
merge reaches them from `main/rendor-staging`), or if atys reformats
something again. The protocol items of the table in section 1 can be taken
one by one, each as a deliberate atys protocol step.

What stays true after that merge: core4 does not know what the game added
on its side. Before a core4 step, read the range of core4 commits against
the game's own code and data (its interface XML and Lua, its saved
characters, its web pages) and not only the conflicts: what breaks the
game has so far always sat in code that merged without a conflict. What
the game needs in another form goes onto core4 under `RYZOM_FORGE`
(`#ifdef RYZOM_FORGE` in C++, `<if flags="!ryzom_forge" />` in the
interface XML), not into an edit that only the merge branch has.
