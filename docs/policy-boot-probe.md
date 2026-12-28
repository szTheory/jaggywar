# Policy boot probe

**Insufficient evidence.** A fresh machine admitted the raw cartridge under the
policy boot profile. While checking the vector table, the observer asked the
inspection API for more RAM than it permits, and it stopped before guest
execution.

The cause was found by inspecting the observer against the public read contract,
because no status was logged at the time. This was an observer defect and says
nothing about the guest.

The budget and the classification table were fixed before the run, in the
[policy boot contract](policy-boot.md). The decision that class carries is to
stop and record the result as inconclusive. No guest blocker is confirmed, and
the prediction remains untested.
