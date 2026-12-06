# Master development

Rohit owns the Arduino master. Vishal owns the FPGA slave. Preserve the existing MASTER and SLAVE Vivado trees. Windows resolves directory names without case sensitivity, so place new MCU sources under firmware/. Work on feature/master-firmware, tracking origin/feature/master-firmware. Fetch origin at integration checkpoints, inspect differences and leave merges to human review. Never rewrite shared history or push to master.

Use the guide-confirmed algorithm. Poll all enabled channels before servicing any. Read each eligible snapshot in full, sequentially by default. The threshold is 128 bytes. For a smaller positive count, flush after three consecutive unchanged comparisons. Reset tracking after changes, zero, failed observation or service. Restart polling immediately after service. Input rate, diagnostic occupancy warnings and physical transfer chunk size must never affect selection. Keep one-, two- and four-slave profiles on the same scheduler.

Treat docs/ICD.md as a proposal until both developers approve a named revision. Preserve compact transaction lengths. Record conflicts with source references in docs/COMPATIBILITY.md. Require confirmed pin mapping, CS/MISO behaviour and response timing before physical integration. Keep generated data synthetic. Keep credentials, toolchains and builds outside commits.

Review PROJECT_STATUS.md, PLANS.md and docs/TEST_RESULTS.md on resumption. Compile and test each increment. Record simulated, analytical, compiled and hardware evidence distinctly. Check branch and staged paths, commit only intended files, push to the authorized branch, then compare HEAD to git ls-remote --heads origin feature/master-firmware. Record the verified hash in the following checkpoint or handoff.
