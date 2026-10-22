#include "SymbolTable.h"
#include "FunctionNameCollector.h"
#include "LocalNameCollector.h"
#include "TypeNameCollector.h"
#include "ASTLambdaExpr.h"
#include "PrettyPrinter.h"
#include "../SemanticLogging.h"

#include <sstream>

std::shared_ptr<SymbolTable> SymbolTable::build(ASTProgram *p) {
  SEMANTIC_LOG(1, "symbol-table") << "start";
  auto fMap = FunctionNameCollector::build(p);
  std::map<std::string, std::map<std::string, ASTDeclNode *>> lamMap;
  auto lMap = LocalNameCollector::build(p, fMap, &lamMap);
  auto [tMap, cMap] = TypeNameCollector::build(p);
  std::size_t localCount = 0;
  for (const auto &scope : lMap) {
    localCount += scope.second.size();
  }
  SEMANTIC_LOG(1, "symbol-table")
      << "complete functions=" << fMap.size() << " locals=" << localCount
      << " types=" << tMap.size() << " constructors=" << cMap.size()
      << " lambdas=" << lamMap.size();
  return std::make_shared<SymbolTable>(fMap, lMap, tMap, cMap, lamMap);
}

ASTDeclNode *SymbolTable::getFunction(std::string s) {
  auto func = functionNames.find(s);
  if (func == functionNames.end()) {
    return nullptr;
  }
  return func->second.first;
}

bool SymbolTable::getPoly(std::string s) {
  auto func = functionNames.find(s);
  if (func == functionNames.end()) {
    return false;
  }
  return func->second.second;
}

void SymbolTable::setPoly(std::string s) {
  auto func = functionNames.find(s);
  if (func != functionNames.end()) {
    func->second.second = true;
  }
}

std::vector<ASTDeclNode *> SymbolTable::getFunctions() {
  std::vector<ASTDeclNode *> funDecls;
  for (auto &pair : functionNames) {
    funDecls.push_back(pair.second.first);
  }
  return funDecls;
}

ASTDeclNode *SymbolTable::getLocal(std::string s, ASTDeclNode *f) {
  auto lMap = localNames.find(f)->second;
  auto local = lMap.find(s);
  if (local == lMap.end()) {
    return nullptr;
  }
  return local->second;
}

std::vector<ASTDeclNode *> SymbolTable::getLocals(ASTDeclNode *f) {
  auto lMap = localNames.find(f)->second;
  std::vector<ASTDeclNode *> localDecls;
  for (auto &pair : lMap) {
    localDecls.push_back(pair.second);
  }
  return localDecls;
}

ASTSumTypeDecl *SymbolTable::getSumType(std::string name) {
  auto it = typeNames.find(name);
  return it == typeNames.end() ? nullptr : it->second;
}

ASTSumVariant *SymbolTable::getConstructor(std::string tag) {
  auto it = constructorNames.find(tag);
  return it == constructorNames.end() ? nullptr : it->second;
}

std::vector<std::string> SymbolTable::getSumTypes() {
  std::vector<std::string> names;
  for (auto &p : typeNames)
    names.push_back(p.first);
  return names;
}

ASTSumTypeDecl *SymbolTable::getConstructorOwner(std::string tag) {
  for (auto &p : typeNames) {
    for (auto *v : p.second->getVariants()) {
      if (v->getTag() == tag)
        return p.second;
    }
  }
  return nullptr;
}

std::vector<std::string> SymbolTable::getLambdas() {
  std::vector<std::string> designations;
  for (const auto &e : lambdaParams)
    designations.push_back(e.first);
  return designations;
}

std::string SymbolTable::designate(ASTLambdaExpr *lambda) {
  return PrettyPrinter::toSource(lambda) + " @" +
         std::to_string(lambda->getLine()) + ":" +
         std::to_string(lambda->getColumn());
}

std::vector<ASTDeclNode *>
SymbolTable::getLambdaParams(std::string designation) {
  std::vector<ASTDeclNode *> params;
  auto lambda = lambdaParams.find(designation);
  if (lambda == lambdaParams.end())
    return params;
  for (const auto &p : lambda->second)
    params.push_back(p.second);
  return params;
}

void SymbolTable::print(std::ostream &s) {
  s << "Functions : {";
  const char *sep = "";
  for (const auto &e : functionNames) {
    s << sep << e.first;
    sep = ", ";
  }
  s << "}\n";

  // A lambda is reported separately from functions: it has no name, it is an
  // expression, and its parameters are not locals of any function.
  if (!lambdaParams.empty()) {
    s << "Lambdas : {";
    sep = "";
    for (const auto &lambda : lambdaParams) {
      s << sep << lambda.first;
      sep = ", ";
    }
    s << "}\n";
  }

  for (const auto &f : localNames) {
    s << "Locals for function " + f.first->getName() + " : {";
    sep = "";
    for (const auto &l : f.second) {
      s << sep << l.first;
      sep = ", ";
    }
    s << "}\n";
  }

  for (const auto &lambda : lambdaParams) {
    s << "Params for lambda " + lambda.first + " : {";
    sep = "";
    for (const auto &p : lambda.second) {
      s << sep << p.first;
      sep = ", ";
    }
    s << "}\n";
  }
}
