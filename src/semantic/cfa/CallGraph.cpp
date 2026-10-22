#include "CallGraph.h"
#include "LambdaFlow.h"
#include "../SemanticLogging.h"

#include <algorithm>

std::shared_ptr<CallGraph> CallGraph::build(ASTProgram *ast, SymbolTable *st) {
    SEMANTIC_LOG(1, "call-graph") << "start";
  auto cfa = CFAnalyzer::analyze(ast, st);
  auto cgb = CallGraphBuilder::build(ast, cfa);
    auto result = std::make_shared<CallGraph>(
      cgb.getCallGraph(), cgb.getMayCall(), cgb.getCallSiteCaller(),
      ast->getFunctions(), cgb.getFunMap());
    // SOP: lambdas are callables too, resolved by the same analysis with
    // lambdas as its tokens.
    result->mayCallLambda = LambdaFlow::analyze(ast, st, cgb.getMayCall());
    SEMANTIC_LOG(1, "call-graph")
      << "complete vertices=" << result->getTotalVertices()
      << " edges=" << result->getTotalEdges();
    return result;
}

int CallGraph::getTotalVertices() { return total_vertices; }

int CallGraph::getTotalEdges() {
  int total_edges = 0;
  for (auto pair : callGraph) {
    for (auto dest : pair.second)
      total_edges++;
  }
  return total_edges;
} // LCOV_EXCL_LINE

std::vector<ASTFunction *> CallGraph::getVertices() { return vertices; }

std::vector<std::pair<ASTFunction *, ASTFunction *>> CallGraph::getEdges() {
  for (auto pair : callGraph) {
    for (auto dest : pair.second) {
      std::pair edge = std::make_pair(pair.first, dest);
      edges.push_back(edge);
    }
  }
  return edges;
} // LCOV_EXCL_LINE

std::set<ASTFunction *> CallGraph::getCalledFuns(ASTFunAppExpr *e) {
  return mayCall[e];
}

std::set<ASTLambdaExpr *> CallGraph::getCalledLambdas(ASTFunAppExpr *e) {
  auto it = mayCallLambda.find(e);
  if (it == mayCallLambda.end()) {
    return {};
  }
  return it->second;
}

std::set<ASTLambdaExpr *> CallGraph::getLambdaCallees(ASTFunction *f) {
  std::set<ASTLambdaExpr *> callees;
  for (const auto &[call, lambdas] : mayCallLambda) {
    auto caller = callSiteCaller.find(call);
    if (caller != callSiteCaller.end() && caller->second == f) {
      callees.insert(lambdas.begin(), lambdas.end());
    }
  }
  return callees;
}

std::set<ASTFunction *> CallGraph::getCallees(ASTFunction *f) {
  if (callGraph.find(f) != callGraph.end()) {
    return callGraph.find(f)->second;
  } else {
    std::set<ASTFunction *> callees;
    return callees;
  }
}

std::set<ASTFunction *> CallGraph::getCallees(std::string caller) {
  // iterate map and if function name matches return the list
  std::set<ASTFunction *> callees;
  for (auto fun : callGraph)
    if (fun.first->getName().compare(caller) == 0)
      callees = callGraph.find(fun.first)->second;
  return callees;
}

std::set<std::string> CallGraph::getCallers(std::string callee) {
  std::set<std::string> callers;
  for (auto pair : callGraph) {
    for (auto callee_ : pair.second) {
      if (callee_->getName().compare(callee) == 0)
        callers.insert(pair.first->getName());
    }
  }
  return callers;
}

std::set<ASTFunction *> CallGraph::getCallers(ASTFunction *f) {

  std::set<ASTFunction *> callers;
  for (auto pair : callGraph) {
    if (pair.second.find(f) != pair.second.end())
      callers.insert(pair.first);
  }
  return callers;
}

void CallGraph::print(std::ostream &str) {
  str << "digraph CFG{\n";
  std::map<ASTFunction *, int> inds;
  int i = 0;

  for (auto f : vertices) {
    inds[f] = i++;
    str << "a" << inds[f] << " [label=\"" << f->getName() << "\"];\n";
  }
  for (auto pair : callGraph) {
    for (auto dest : pair.second) {
      str << "a" << inds[pair.first] << " -> a" << inds[dest] << ";\n";
    }
  }
  // SOP: a lambda node, labelled by its position (the views that can render
  // source designate it by its text as well).
  std::map<ASTLambdaExpr *, int> lambdaInds;
  int l = 0;
  for (auto f : vertices) {
    for (auto *lambda : getLambdaCallees(f)) {
      if (lambdaInds.emplace(lambda, l).second) {
        str << "l" << l << " [label=\"lambda@" << lambda->getLine() << ":"
            << lambda->getColumn() << "\"];\n";
        l++;
      }
      str << "a" << inds[f] << " -> l" << lambdaInds[lambda] << ";\n";
    }
  }
  str << "}\n";
}

bool CallGraph::existEdge(std::string caller, std::string callee) {
  for (std::pair<ASTFunction *, ASTFunction *> edge : getEdges()) {
    if ((edge.first->getName().compare(caller) == 0) &&
        (edge.second->getName().compare(callee) == 0))
      return true;
  }
  return false;
}

ASTFunction *CallGraph::getASTFun(std::string f_name) {
  return fromFunNameToASTFuns[f_name];
}

std::vector<CallGraph::CfaConstraintRecord> CallGraph::getConstraintRecords() {
  std::vector<CfaConstraintRecord> records;
  records.reserve(mayCall.size());

  for (const auto &entry : mayCall) {
    auto *call = entry.first;
    auto callerIt = callSiteCaller.find(call);
    std::string callerName =
        callerIt != callSiteCaller.end() ? callerIt->second->getName() : "<unknown>";

    records.push_back({call, callerName, entry.second});
  }

  std::sort(records.begin(), records.end(), [](const auto &a, const auto &b) {
    if (a.call->getLine() != b.call->getLine())
      return a.call->getLine() < b.call->getLine();
    if (a.call->getColumn() != b.call->getColumn())
      return a.call->getColumn() < b.call->getColumn();
    return a.callerName < b.callerName;
  });

  return records;
}
