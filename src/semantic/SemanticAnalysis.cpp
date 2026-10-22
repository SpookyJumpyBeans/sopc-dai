#include "SemanticAnalysis.h"
#include "BorrowChecker.h"
#include "OwnershipTypeRules.h"
#include "CheckAssignable.h"
#include "CheckCaseCompleteness.h"
#include "CheckPatternTypes.h"
#include "CheckSumTypeNames.h"
#include "DestructionPass.h"
#include "MoveAnalysis.h"
#include "OwnershipClassifier.h"
#include "SemanticLogging.h"

std::shared_ptr<SemanticAnalysis> SemanticAnalysis::analyze(ASTProgram *ast) {
  SEMANTIC_LOG(1, "pipeline") << "start";
  auto symTable = SymbolTable::build(ast);
  CheckAssignable::check(ast);
  BorrowChecker::check(ast);
  CheckSumTypeNames::check(ast);
  CheckCaseCompleteness::check(ast);
  CheckPatternTypes::check(ast);

  // Build source-level CFGs before later semantic phases mutate the AST
  // (e.g., destruction insertion).
  auto intraproceduralCFGs = IntraproceduralCFGs::build(ast);
  auto callGraph = CallGraph::build(ast, symTable.get());
  auto typeResults = TypeInference::run(ast, callGraph.get(), symTable.get());
  OwnershipTypeRules::checkAllocPayloads(ast, typeResults.get());
  OwnershipTypeRules::checkSeqSlices(ast, typeResults.get());
  OwnershipTypeRules::checkLambdas(ast, typeResults.get());
  OwnershipTypeRules::checkComparisons(ast, symTable.get(), typeResults.get());
  auto ownershipClassifier = std::make_shared<OwnershipClassifier>(
      symTable.get(), typeResults.get());
  auto functionEffectSummaries = FunctionEffectSummaries::build(
      ast, symTable.get(), typeResults.get(), ownershipClassifier.get(),
      callGraph.get());
  auto positionRequirements = BorrowChecker::checkPositions(
      ast, symTable.get(), typeResults.get(), ownershipClassifier.get(),
      functionEffectSummaries.get());
  functionEffectSummaries->resolveRequirements(&positionRequirements);
  OwnershipTypeRules::checkBorrowComponents(ast, symTable.get(), typeResults.get());
  MoveAnalysis moves(ast, symTable.get(), ownershipClassifier.get(),
               functionEffectSummaries.get());
  DestructionPass::run(ast, moves.destructionPlan());
  auto destructionPlan =
      std::make_shared<MoveAnalysis::DestructionPlan>(moves.destructionPlan());
  SEMANTIC_LOG(1, "pipeline") << "complete";
  return std::make_shared<SemanticAnalysis>(symTable, intraproceduralCFGs,
                                            typeResults, callGraph,
                                            ownershipClassifier,
                                            functionEffectSummaries,
                                            destructionPlan);
}

SymbolTable *SemanticAnalysis::getSymbolTable() { return symTable.get(); };

IntraproceduralCFGs *SemanticAnalysis::getIntraproceduralCFGs() {
  return intraproceduralCFGs.get();
};

TypeInference *SemanticAnalysis::getTypeResults() { return typeResults.get(); };

CallGraph *SemanticAnalysis::getCallGraph() { return callGraph.get(); };

OwnershipClassifier *SemanticAnalysis::getOwnershipClassifier() {
  return ownershipClassifier.get();
};

FunctionEffectSummaries *SemanticAnalysis::getFunctionEffectSummaries() {
  return functionEffectSummaries.get();
};
