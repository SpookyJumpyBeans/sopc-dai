#pragma once

#include "ASTNode.h"
#include "ASTProgram.h"
#include "FunctionEffectSummaries.h"
#include "MoveAnalysis.h"
#include "OwnershipClassifier.h"
#include "SymbolTable.h"
#include "TypeInference.h"
#include "cfg/IntraproceduralCFGs.h"
#include "cfa/CallGraph.h" //call graph builder header
#include <memory>

class SequenceOptFacts;

/*! \class SemanticAnalysis
 *  \brief Stores the results of semantic analysis passes.
 *
 * This class provides the analyze method to run a set of semantic analyses,
 * including l-value checking for assignment statements, proper use of symbols,
 * and type checking and control flow analysis \sa SymbolTable \sa TypeInference
 * \sa CallGraph
 */
class SemanticAnalysis {
  std::shared_ptr<SymbolTable> symTable;
  std::shared_ptr<IntraproceduralCFGs> intraproceduralCFGs;
  std::shared_ptr<TypeInference> typeResults;
  std::shared_ptr<CallGraph> callGraph;
  std::shared_ptr<OwnershipClassifier> ownershipClassifier;
  std::shared_ptr<FunctionEffectSummaries> functionEffectSummaries;
  std::shared_ptr<MoveAnalysis::DestructionPlan> destructionPlan;

public:
  SemanticAnalysis(std::shared_ptr<SymbolTable> s,
                   std::shared_ptr<IntraproceduralCFGs> cfgs,
                   std::shared_ptr<TypeInference> t,
                   std::shared_ptr<CallGraph> cg,
                   std::shared_ptr<OwnershipClassifier> oc,
                   std::shared_ptr<FunctionEffectSummaries> fe,
                   std::shared_ptr<MoveAnalysis::DestructionPlan> plan = nullptr)
      : symTable(std::move(s)), intraproceduralCFGs(std::move(cfgs)),
        typeResults(std::move(t)),
        callGraph(std::move(cg)), ownershipClassifier(std::move(oc)),
        functionEffectSummaries(std::move(fe)),
        destructionPlan(std::move(plan)) {}

  /*! \brief Where destruction and frees go, decided by MoveAnalysis. Code
   *  generation executes it; it decides nothing about ownership itself. */
  const MoveAnalysis::DestructionPlan *getDestructionPlan() const {
    return destructionPlan.get();
  }

  /*! \brief Deliverable 5: the sequence optimization facts code generation
   *  acts on (`topc --opt=sop`), or nullptr to generate as in Deliverable 4.
   *  Not owned. */
  void setSequenceOptFacts(const SequenceOptFacts *facts) {
    sequenceOptFacts = facts;
  }
  const SequenceOptFacts *getSequenceOptFacts() const {
    return sequenceOptFacts;
  }

private:
  const SequenceOptFacts *sequenceOptFacts = nullptr;

public:

  /*! \fn analyze
   *  \brief Perform semantic analysis on program AST.
   *
   * Run weeding, symbol, and type checking and control flow analysis.  Errors
   * in any of these result in a SemanticError.  If no errors then ownership of
   * semantic analysis results are transferred to caller. \sa SemanticError
   * \param ast The program AST
   * \return The unique pointer to the semantic analysis structure.
   */
  [[nodiscard]] static std::shared_ptr<SemanticAnalysis> analyze(ASTProgram *ast);

  /*! \fn getSymbolTable
   *  \brief Returns the symbol table computed for the program.
   * \sa SymbolTable
   */
  SymbolTable *getSymbolTable();

  /*! \fn getIntraproceduralCFGs
   *  \brief Returns the source-level intraprocedural CFG result.
   */
  IntraproceduralCFGs *getIntraproceduralCFGs();

  /*! \fn getTypeResults
   *  \brief Returns the type inference results.
   * \sa TypeInference
   */
  TypeInference *getTypeResults();

  /*! \fn getCallGraph
   *  \brief Returns the call graph for the program.
   * \sa CallGraph
   */
  CallGraph *getCallGraph();

  /*! \fn getOwnershipClassifier
   *  \brief Returns the ownership classifier result.
   * \sa OwnershipClassifier
   */
  OwnershipClassifier *getOwnershipClassifier();

  /*! \fn getFunctionEffectSummaries
   *  \brief Returns the inter-procedural function effect summaries.
   */
  FunctionEffectSummaries *getFunctionEffectSummaries();
};
