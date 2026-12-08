#pragma once

#include "llvm/IR/Module.h"

/*! \class Optimizer
 *  \brief routines to optimize generated code.
 */
class Optimizer {
public:
  /*! \brief optimize LLVM module.
   *
   * Apply a series of basic optimization passes to the given LLVM module.
   * \param theModule an LLVM module to be optimized
   */
  static void optimize(llvm::Module *theModule, bool asan = false);

  /*! \brief Deliverable 5: optimize with LLVM's standard -O2 pipeline
   *  (`--opt=std`, and after the SOP transformations for `--opt=sop`).
   *
   * \param theModule an LLVM module to be optimized
   * \param asan instrument with AddressSanitizer afterwards, as optimize()
   */
  static void optimizeStandard(llvm::Module *theModule, bool asan = false);

  /*! \brief Instrument every defined function with AddressSanitizer.
   *
   * Used by optimize() when \p asan is set, and directly when optimization is
   * disabled, so that --san means the same thing with and without -do.
   */
  static void instrumentAddressSanitizer(llvm::Module *theModule);
};
