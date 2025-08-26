KAU 2024 마이크로프로세서 Team Project

Develop a cycle-accurate ISS for RV32I using C.
• Support the instructions: lw, sw, add, addi, sub, and, or, beq, bne.
• Consider the 5-stage pipeline described in the textbook (in 329p).
- Must consider the hazards, might occur in the pipeline, along with the avoidance for
them.
• Command-line interface (CLI; c.f. GUI)
- ↵ : Next cycle
- v ↵ : Displaying the current contents in the register file
- e ↵ : Execute to the end and exit the program, displaying the final contents in the
register file.
• Use the cross-toolchain for making a test vector (test binary preloaded to
the instruction memory)
