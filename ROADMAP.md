# Paraelio Music — Release Infrastructure Roadmap

## 1. Objective

Transform the existing release workflow into a deterministic, secure, modular, efficient, and extensible release infrastructure.

The resulting infrastructure must:

- Produce traceable and reproducible releases.
- Minimize unnecessary compilation and dependency installation.
- Prevent incomplete or invalid releases from becoming public.
- Validate the actual distributed binaries in isolated environments.
- Support recovery from transient infrastructure failures.
- Reduce maintenance complexity and agent token consumption.
- Prepare the project for future multiplatform distribution.

The Linux release pipeline must remain operational throughout the migration.

## 2. Engineering principles

All implementation phases must follow these principles:

- Deterministic tooling over agent-driven interpretation.
- Explicit dependencies over implicit environment assumptions.
- Immutable references over mutable branches.
- Automated validation over manual verification.
- Idempotent operations over destructive recovery.
- Least-privilege permissions.
- Fail-closed publication.
- Small, independently verifiable changes.
- Backward compatibility with existing installations and updaters.
- Measured optimization over speculative optimization.
- Minimal architectural complexity.

Existing security guarantees must not be weakened to improve performance or simplify implementation.

---

## Phase 0 — Audit and baseline

**Priority:** Critical

### Objectives

Establish a reliable baseline before modifying the release infrastructure.

### Tasks

- [ ] Inspect all existing release workflows, scripts, tests, and packaging mechanisms.
- [ ] Identify functionality already implemented outside the workflow YAML.
- [ ] Map dependencies between the frontend, backend, updater, and release scripts.
- [ ] Document the current release lifecycle.
- [ ] Identify duplicated operations across CI and release workflows.
- [ ] Analyze existing GitHub Actions execution logs.
- [ ] Measure dependency installation time.
- [ ] Measure Qt installation time.
- [ ] Measure backend compilation time.
- [ ] Measure frontend compilation time.
- [ ] Measure packaging and test execution time.
- [ ] Measure artifact size and upload/download time.
- [ ] Identify operations that can be cached or executed independently.
- [ ] Audit secret exposure, artifact accessibility, and cache boundaries.
- [ ] Inspect existing `agt` capabilities before implementing new tooling.
- [ ] Record baseline measurements in `docs/release/baseline.md`.

### Deliverables

- Release infrastructure audit.
- Dependency graph.
- Performance baseline.
- Security assessment.
- Prioritized list of identified weaknesses.

### Completion gate

- The existing release pipeline is fully understood.
- Current behavior is documented.
- Performance bottlenecks are supported by measurements.
- Existing functionality will not be unnecessarily reimplemented.

---

## Phase 1 — Deterministic build inputs

**Priority:** Critical

### Objectives

Eliminate mutable and undocumented build inputs.

### Tasks

- [ ] Introduce a version-controlled release dependency manifest.
- [ ] Replace the backend `main` reference with an immutable commit SHA.
- [ ] Validate the backend commit before checkout.
- [ ] Pin the Python patch version where practical.
- [ ] Lock Python transitive dependencies.
- [ ] Validate dependency integrity using hashes where supported.
- [ ] Preserve GitHub Actions SHA pinning.
- [ ] Explicitly define Qt, compiler, CMake, and packaging tool versions.
- [ ] Record runner image metadata and system dependency versions.
- [ ] Validate frontend and backend IPC compatibility.
- [ ] Validate consistency between release tags and application versions.
- [ ] Validate that the release commit belongs to the protected main branch history.
- [ ] Validate the corresponding changelog entry.
- [ ] Generate a machine-readable build manifest.
- [ ] Define a deterministic process for updating the backend dependency.

### Proposed manifest

`release.lock.json`

```json
{
  "schema_version": 1,
  "backend": {
    "repository": "Caetanoag/muse-backend",
    "commit": "<immutable-commit-sha>"
  },
  "toolchain": {
    "qt": "6.8.3",
    "python": "<pinned-version>",
    "aqtinstall": "3.3.0"
  },
  "targets": [
    "linux-x86_64"
  ]
}
```

The final schema must be determined from the actual project requirements identified during Phase 0.

### Completion gate

- No release dependency relies on an unpinned branch.
- Every release identifies its exact frontend and backend revisions.
- Missing or invalid build inputs cause immediate failure.
- Historical release inputs can be reconstructed.
- Remaining sources of non-reproducibility are documented.

---

## Phase 2 — Release validation and isolation

**Priority:** Critical

### Objectives

Ensure that releases are validated independently of the build environment.

### Tasks

- [ ] Introduce a dedicated preflight validation stage.
- [ ] Move inexpensive validation ahead of expensive compilation.
- [ ] Verify the required CI checks against the exact release commit.
- [ ] Handle pending CI checks without permitting invalid publication.
- [ ] Reject invalid version tags.
- [ ] Reject inconsistent application versions.
- [ ] Reject missing changelog entries.
- [ ] Verify expected artifact names and formats.
- [ ] Separate build-time and runtime environments.
- [ ] Create an isolated package verification job.
- [ ] Remove inherited Qt SDK paths from runtime validation.
- [ ] Verify that packaged applications do not depend on build directories.
- [ ] Validate dynamic library resolution.
- [ ] Validate Qt platform plugins and QML imports.
- [ ] Validate packaged backend startup and termination.
- [ ] Validate frontend/backend IPC communication.
- [ ] Validate installation in a clean environment.
- [ ] Validate installation under paths containing spaces.
- [ ] Validate updater behavior using the distributed updater binary.
- [ ] Validate failed-update recovery.
- [ ] Validate migrations from supported historical versions.
- [ ] Validate uninstallation.
- [ ] Ensure mandatory integration tests cannot silently skip.
- [ ] Preserve sanitized failure diagnostics.

### Verification environments

Initially validate:

| Environment | Purpose |
|---|---|
| Ubuntu 24.04 | Baseline runtime compatibility |
| Clean Linux environment | Detect missing bundled dependencies |
| Arch Linux | Rolling-release compatibility |
| X11 | Existing graphical smoke tests |
| Wayland | Native session compatibility |

Additional environments must be introduced according to the documented support policy and observed regressions.

### Completion gate

- The packaged application runs without access to the Qt development SDK.
- All mandatory integration tests pass.
- Missing runtime dependencies cause a release failure.
- Installation and update regressions prevent publication.
- Runtime verification does not depend on the original build workspace.

---

## Phase 3 — Build performance optimization

**Priority:** High

### Objectives

Reduce release duration and compute consumption without compromising correctness.

### Tasks

#### Dependency caching

- [ ] Implement Qt SDK caching.
- [ ] Key Qt caches by version, architecture, platform, and installed modules.
- [ ] Implement pip download caching.
- [ ] Key Python caches using dependency lockfile hashes.
- [ ] Evaluate caching of public build dependencies.
- [ ] Define explicit cache invalidation rules.
- [ ] Ensure cache misses never prevent successful builds.
- [ ] Prevent private backend source code and confidential build products from entering publicly accessible caches.

#### Compilation optimization

- [ ] Integrate `ccache` with CMake.
- [ ] Configure compiler cache size limits.
- [ ] Validate compiler cache compatibility.
- [ ] Configure appropriate compilation parallelism.
- [ ] Eliminate redundant frontend compilation.
- [ ] Eliminate redundant backend compilation where possible.
- [ ] Investigate unnecessary package duplication.

#### Workflow optimization

- [ ] Parallelize independent validation operations where beneficial.
- [ ] Avoid unnecessary artifact compression.
- [ ] Minimize artifact transfers between jobs.
- [ ] Introduce explicit job and network operation timeouts.
- [ ] Implement bounded retries for transient network failures.
- [ ] Measure job startup and artifact transfer overhead.

#### Benchmarking

- [ ] Measure cold-cache builds.
- [ ] Measure warm-cache builds.
- [ ] Measure compiler cache hit rates.
- [ ] Compare results against Phase 0.
- [ ] Document regressions and improvements.

### Initial performance targets

These are provisional targets and must be adjusted after baseline measurements.

| Metric | Target |
|---|---|
| Warm-cache release duration | At least 40% reduction |
| Qt installation on cache hit | Eliminate repeated downloads |
| Redundant compilation | Zero |
| Mandatory test coverage | No regression |
| Release artifact size | No unexplained increase |
| Cache correctness | Cold and warm builds pass identical validation |

### Completion gate

- Performance improvements are demonstrated through measurements.
- Cold-cache builds remain functional.
- Cache invalidation behaves correctly.
- No confidential material is exposed.
- Optimizations do not reduce release verification coverage.

---

## Phase 4 — Workflow modularization

**Priority:** High

### Objectives

Separate orchestration from implementation and establish reusable release infrastructure.

### Tasks

- [ ] Extract complex inline shell logic into version-controlled scripts.
- [ ] Define explicit interfaces for release scripts.
- [ ] Add local execution support.
- [ ] Introduce reusable workflows where independent jobs are required.
- [ ] Introduce composite actions where environment setup is duplicated.
- [ ] Centralize dependency resolution.
- [ ] Centralize artifact naming conventions.
- [ ] Centralize release manifest generation.
- [ ] Centralize release validation.
- [ ] Separate build, verification, and publication responsibilities.
- [ ] Preserve explicit permissions at each job boundary.
- [ ] Add static validation using `actionlint`.
- [ ] Add shell validation using `ShellCheck`.
- [ ] Add automated tests for extracted scripts.
- [ ] Remove obsolete workflow implementations.
- [ ] Document the resulting architecture.

### Proposed repository structure

```
.github/
├── actions/
│   ├── setup-qt/
│   └── setup-toolchain/
└── workflows/
    ├── ci.yml
    ├── release.yml
    ├── build-linux.yml
    └── verify-linux.yml

scripts/
└── release/
    ├── preflight.sh
    ├── resolve-dependencies.py
    ├── build-backend.sh
    ├── package.sh
    ├── verify.sh
    ├── generate-manifest.py
    ├── generate-notes.py
    └── publish.sh

tests/
└── release/

docs/
└── release/
    ├── architecture.md
    ├── baseline.md
    ├── recovery.md
    └── security.md

release.lock.json
CHANGELOG.md
```

This structure is illustrative. Existing scripts should be reused or reorganized rather than duplicated.

### Target execution graph

```
Release trigger
       |
       v
Preflight validation
       |
       v
Build and package
       |
       v
Isolated verification
       |
       v
Release metadata and provenance
       |
       v
Draft publication
       |
       v
Remote asset verification
       |
       v
Publish release
       |
       v
Post-publication audit
```

### Completion gate

- The main release workflow primarily orchestrates execution.
- Release scripts can be tested independently.
- Build logic is not duplicated across workflows.
- Workflow and script validation passes.
- Existing release behavior remains compatible.

---

## Phase 5 — Reliable release publication

**Priority:** Critical

### Objectives

Prevent empty, incomplete, duplicated, or inconsistent public releases.

### Tasks

#### Release preparation

- [ ] Validate the release tag against the built commit.
- [ ] Validate all required artifacts before publication.
- [ ] Generate release notes from the corresponding changelog entry.
- [ ] Reject empty release notes.
- [ ] Include installation and upgrade instructions.
- [ ] Generate release checksums.
- [ ] Generate a release manifest containing artifact names, sizes, and hashes.

#### Draft publication

- [ ] Create or recover a draft release.
- [ ] Upload all required release assets.
- [ ] Support retrying interrupted uploads.
- [ ] Detect conflicting assets.
- [ ] Verify uploaded asset sizes.
- [ ] Verify uploaded asset integrity.
- [ ] Prevent publication when required assets are missing.
- [ ] Publish the draft only after successful verification.

#### Idempotency and recovery

- [ ] Detect existing published releases.
- [ ] Treat an already published and matching release as a successful no-op.
- [ ] Reject conflicting published releases.
- [ ] Prevent silent modification of published binaries.
- [ ] Implement a publication-only recovery path.
- [ ] Allow recovery using previously verified artifacts.
- [ ] Validate artifact provenance before recovery.
- [ ] Prevent concurrent publication of the same version.
- [ ] Document recovery from interrupted releases.

#### Post-publication verification

- [ ] Verify the published release is associated with the expected tag.
- [ ] Verify release notes are present.
- [ ] Verify every required asset is downloadable.
- [ ] Verify published checksums.
- [ ] Verify the existing updater can discover and consume the release.
- [ ] Report post-publication failures explicitly.

### Failure scenarios to test

| Scenario | Expected behavior |
|---|---|
| Compilation failure | No public release |
| Runtime test failure | No public release |
| Missing changelog | Abort before publication |
| Interrupted upload | Recoverable draft |
| Corrupted artifact | Reject publication |
| Existing matching release | Successful no-op |
| Existing conflicting release | Fail without mutation |
| Tag changed during execution | Abort publication |
| Network failure | Bounded retry |
| Missing required asset | Keep release unpublished |
| Recovery artifact mismatch | Reject recovery |

### Completion gate

- Empty and incomplete releases cannot become public.
- Publication retries do not require unnecessary recompilation.
- Repeated publication is safe.
- Published assets match verified build artifacts.
- Recovery procedures are documented and tested.

---

## Phase 6 — Supply chain security and provenance

**Priority:** High

### Objectives

Establish verifiable provenance for distributed binaries and strengthen release infrastructure security.

### Tasks

- [ ] Audit all workflow permissions.
- [ ] Preserve read-only permissions for build jobs.
- [ ] Restrict write permissions to publication operations.
- [ ] Isolate backend credentials from public verification jobs.
- [ ] Evaluate replacing long-lived backend tokens with short-lived credentials.
- [ ] Restrict the release environment to authorized references.
- [ ] Configure repository rulesets for release tags.
- [ ] Evaluate immutable GitHub releases.
- [ ] Introduce artifact attestations.
- [ ] Generate an SBOM using SPDX or CycloneDX.
- [ ] Include bundled native and Python dependencies in the SBOM.
- [ ] Audit third-party licenses.
- [ ] Introduce dependency vulnerability scanning.
- [ ] Define a documented vulnerability handling policy.
- [ ] Validate public artifact contents for accidental private source disclosure.
- [ ] Validate public logs for accidental secret disclosure.
- [ ] Document artifact verification instructions for users.
- [ ] Ensure provenance metadata does not expose confidential backend implementation details.

### Required release metadata

Each release must identify:

- Application version.
- Frontend commit SHA.
- Backend commit SHA.
- Build platform.
- Target architecture.
- Toolchain versions.
- Dependency manifest digest.
- Artifact SHA-256 hashes.
- Workflow execution identifier.
- Build provenance.
- Applicable license information.

### Completion gate

- Distributed artifacts have verifiable provenance.
- Release credentials follow least-privilege principles.
- Public artifacts do not expose unintended private content.
- Release dependency information is auditable.
- Security scanning follows an explicit, documented policy.

---

## Phase 7 — Backend decoupling and multiplatform readiness

**Priority:** Medium

### Objectives

Remove unnecessary coupling between frontend and backend compilation and establish support for future platform expansion.

### Tasks

#### Independent backend builds

- [ ] Design an independent backend build pipeline.
- [ ] Produce versioned backend binaries.
- [ ] Generate backend artifact manifests.
- [ ] Validate backend binaries before making them available to frontend builds.
- [ ] Establish an authorized artifact retrieval mechanism.
- [ ] Verify backend artifact integrity and provenance.
- [ ] Define a frontend/backend compatibility contract.
- [ ] Allow frontend releases to consume previously verified backend artifacts.
- [ ] Preserve the ability to rebuild backend binaries from pinned source.
- [ ] Avoid rebuilding the backend when its revision and build configuration have not changed.

#### Platform abstraction

- [ ] Introduce explicit platform and architecture identifiers.
- [ ] Define platform-specific dependency setup.
- [ ] Define platform-specific packaging mechanisms.
- [ ] Define a common artifact manifest schema.
- [ ] Introduce target-aware artifact naming.
- [ ] Remove unnecessary Linux assumptions from platform-independent scripts.
- [ ] Prepare release aggregation for multiple platforms.
- [ ] Define mandatory verification for each supported target.
- [ ] Document requirements for adding Windows support.

### Target platform roadmap

| Target | Status |
|---|---|
| Linux x86_64 | Production |
| Windows x86_64 | Planned |
| Linux ARM64 | Evaluation |
| macOS | Out of scope |

Actual Windows application porting is outside the scope of this infrastructure roadmap.

### Completion gate

- Frontend releases can consume independently verified backend artifacts.
- Backend revisions remain explicitly pinned.
- Adding a platform does not require redesigning release publication.
- Linux release functionality remains unaffected.

---

## 3. Agent Toolkit integration

Agent Toolkit integration is a continuous activity across all phases, not a separate migration phase.

Agents must use existing `agt` commands whenever they provide an appropriate deterministic solution.

Potential capabilities to evaluate:

| Operation | Proposed capability |
|---|---|
| Release manifest validation | `agt release validate` |
| Git reference validation | `agt release verify-ref` |
| Required CI check inspection | `agt release check-ci` |
| Changelog extraction | `agt release notes` |
| Artifact integrity verification | `agt artifact verify` |
| Workflow failure summarization | `agt ci diagnose` |
| Dynamic dependency inspection | `agt binary inspect` |
| Release publication auditing | `agt release audit` |

These commands are proposals, not assumptions about currently implemented functionality.

When a recurring deterministic operation is not supported by Agent Toolkit, record it with:

- Operation description.
- Execution frequency.
- Estimated token consumption.
- Estimated potential token savings.
- Deterministic implementation feasibility.
- Reusability across projects.
- Implementation priority.

Candidate improvements must be recorded in the Agent Toolkit `NEXT_STEPS.md`.

The release infrastructure must not become dependent on experimental Agent Toolkit features. Cross-repository changes require explicit authorization.

---

## 4. Execution protocol

### Workflow

For each implementation task:

1. Inspect the relevant implementation.
2. Identify existing deterministic tools.
3. Define measurable acceptance criteria.
4. Create a scoped implementation branch.
5. Implement the smallest coherent change.
6. Add or update automated tests.
7. Execute relevant local validation.
8. Create Conventional Commits.
9. Open a focused pull request.
10. Wait for all required automated checks.
11. Merge only when authorized and validated.
12. Update roadmap progress and implementation documentation.

### Commit policy

- Use Conventional Commits.
- Prefer one commit per modified file, following project guidelines.
- Preserve buildable intermediate states where possible.
- Do not include unrelated modifications.
- Do not rewrite shared history.
- Do not bypass required checks.
- Do not expose credentials or private source material.

### Pull request policy

Each pull request must include:

- Objective.
- Scope.
- Implementation summary.
- Validation performed.
- Performance impact, when applicable.
- Security impact, when applicable.
- Remaining limitations.
- Relevant roadmap tasks.

### Token efficiency

- Prefer deterministic tools over repeated repository inspection.
- Avoid reading entire logs when structured diagnostics are available.
- Use targeted file inspection.
- Reuse existing scripts and tests.
- Store implementation progress in repository documentation.
- Avoid regenerating previously validated artifacts.
- Do not repeatedly investigate resolved issues without new evidence.

---

## 5. Infrastructure quality gates

The completed infrastructure must provide automated checks covering:

| Gate | Purpose |
|---|---|
| Workflow validation | Detect invalid GitHub Actions configuration |
| Shell validation | Detect shell scripting defects |
| Manifest validation | Verify dependency and release metadata |
| Unit tests | Validate release tooling |
| Integration tests | Validate component interaction |
| Runtime tests | Validate distributed packages |
| Security checks | Detect defined supply chain risks |
| Artifact verification | Validate integrity and completeness |
| Publication tests | Validate idempotency and recovery |
| Performance regression checks | Detect unnecessary resource consumption |

No release may bypass mandatory gates.

Exceptions must be explicitly documented, justified, and authorized.

---

## 6. Scope exclusions

The following are outside the immediate scope:

- Rewriting the backend in another programming language.
- Replacing Qt or the frontend architecture.
- Implementing the Windows application port.
- Introducing Kubernetes or distributed build infrastructure.
- Developing a custom package registry.
- Introducing paid infrastructure without demonstrated necessity.
- Replacing GitHub Actions without measurable justification.
- Implementing experimental Agent Toolkit features directly inside Paraelio Music.
- Pursuing bit-for-bit reproducibility at the expense of disproportionate complexity.

---

## 7. Milestones

| Milestone | Required phases | Outcome |
|---|---|---|
| M0 — Infrastructure baseline | 0 | Measured and documented pipeline |
| M1 — Deterministic releases | 1–2 | Pinned inputs and isolated verification |
| M2 — Efficient builds | 3 | Measurable performance improvements |
| M3 — Modular infrastructure | 4 | Maintainable and reusable tooling |
| M4 — Reliable publication | 5 | Recoverable and complete releases |
| M5 — Production hardening | 6 | Auditable distribution |
| M6 — Platform readiness | 7 | Decoupled, extensible infrastructure |

### Paraelio Music 1.7.0 release gate

Before publishing version 1.7.0:

- [ ] Milestones M0 through M5 completed.
- [ ] All critical release infrastructure issues resolved.
- [ ] No known regression in existing Linux installations.
- [ ] Existing updater compatibility preserved.
- [ ] Release notes generated and validated.
- [ ] Publication recovery tested.
- [ ] Cold-cache and warm-cache builds validated.
- [ ] Security and provenance checks operational.
- [ ] Performance improvements documented.
- [ ] At least one end-to-end release rehearsal completed without publishing an unintended production release.

Milestone M6 may be completed after version 1.7.0 unless a dependency discovered during implementation makes it necessary earlier.

---

## 8. Definition of done

The roadmap is complete when Paraelio Music can produce, verify, publish, audit, and recover releases through a deterministic and documented process.

A successful release must require no manual intervention under normal operating conditions.

Failures must be actionable, reproducible, and recoverable without compromising existing releases.

The release infrastructure must reduce operational cost, maintenance complexity, and agent token consumption while improving security, correctness, and extensibility.
