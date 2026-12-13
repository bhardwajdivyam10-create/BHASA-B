# BHASA B SELF-HOSTING COMPILER

## Objective

Implement the BHASA B compiler in BHASA B itself.

## Required compiler components

1. Lexer
   Character-by-character scanning, tokens, source positions.

2. Parser
   Grammar, expressions, statements, AST construction.

3. Semantic analyzer
   Symbol tables, scopes, type checking and diagnostics.

4. Intermediate representation
   Typed instructions, basic blocks and control flow.

5. Optimizer
   Constant folding, propagation and dead-code elimination.

6. Bytecode generator
   Verified bytecode emission compatible with the documented VM format.

7. Bootstrap compiler
   Compile the BHASA B compiler source using the existing compiler.

## Required bootstrap verification

Stage A: Existing C++ compiler compiles compiler written in BHASA B.

Stage B: Generated BHASA B compiler compiles the same compiler source.

Stage C: Compare output and run regression tests.

Stage D: Repeat bootstrap and verify deterministic results.

## Rules

- Preserve existing working C++ compiler.
- Do not claim a component is complete until tests pass.
- Do not invent standard library functions.
- Keep compiler implementation in BHASA B.
- Document every language feature and diagnostic.
- Maintain compatibility with existing bytecode where possible.
