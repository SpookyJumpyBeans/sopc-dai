#pragma once

#include "ASTVisitor.h"

#include <map>
#include <vector>

/*! \class SymbolTable
 *  \brief Performs symbol analysis and records results for subsequent phases.
 *
 * The symbol table maps names of identifiers to declaration nodes.
 * There is a global map of for function names and a local map for
 * each function.  Errors are reported by raising a SemanticError exception.
 * \sa SemanticError
 */
class SymbolTable {
  std::map<std::string, std::pair<ASTDeclNode *, bool>> functionNames;
  std::map<ASTDeclNode *, std::map<std::string, ASTDeclNode *>> localNames;
  // TOP extensions: sum types and constructors
  std::map<std::string, ASTSumTypeDecl *> typeNames;
  std::map<std::string, ASTSumVariant *> constructorNames;
  /* SOP: each lambda's parameters, keyed by the lambda's designation --
   * its normalized source text and position. A lambda is not a function
   * and its parameters are not locals of the enclosing function, so they
   * are held separately from both maps above. */
  std::map<std::string, std::map<std::string, ASTDeclNode *>> lambdaParams;

public:
  SymbolTable(
      std::map<std::string, std::pair<ASTDeclNode *, bool>> fMap,
      std::map<ASTDeclNode *, std::map<std::string, ASTDeclNode *>> lMap,
      std::map<std::string, ASTSumTypeDecl *> tMap = {},
      std::map<std::string, ASTSumVariant *> cMap = {},
      std::map<std::string, std::map<std::string, ASTDeclNode *>> lamMap = {})
      : functionNames(std::move(fMap)), localNames(std::move(lMap)),
        typeNames(std::move(tMap)), constructorNames(std::move(cMap)),
        lambdaParams(std::move(lamMap)) {}

  /*! \brief Return the declaration node for a given function name.
   * \param s The Function name
   * \return The declaration node of the function
   */
  ASTDeclNode *getFunction(std::string s);

  /*! \brief Return an indication of whether the function was declared as
   * polymorphic \param s The Function name \return True if the function is
   * declared polymorphic
   */
  bool getPoly(std::string s);

  /*! \brief Mark a function as polymorphic (called by auto-generalization).
   * \param s The function name
   */
  void setPoly(std::string s);

  /*! \brief Return the declaration nodes for functions in the program.
   */
  std::vector<ASTDeclNode *> getFunctions();

  /*! \brief Return the declaration node for local or a parameter in a function.
   * \param s The local or parameter name
   * \param f The declaration node of the function
   * \return The declaration node of the local or parameter
   */
  ASTDeclNode *getLocal(std::string s, ASTDeclNode *f);

  /*! \brief Return the declaration nodes for locals and parameters in a
   * function. \param f The declaration node of the function.
   */
  std::vector<ASTDeclNode *> getLocals(ASTDeclNode *f);

  /*! \brief Return the declaration node for a sum type by name.
   * \param name The type name (must start with uppercase).
   * \return The ASTSumTypeDecl, or nullptr if not found.
   */
  ASTSumTypeDecl *getSumType(std::string name);

  /*! \brief Return the variant declaration for a constructor tag.
   * \param tag The constructor name (must start with uppercase).
   * \return The ASTSumVariant, or nullptr if not found.
   */
  ASTSumVariant *getConstructor(std::string tag);

  /*! \brief Return all declared sum type names.
   */
  std::vector<std::string> getSumTypes();

  /*! \brief Return the designations of every lambda in the program.
   *
   * A designation is the lambda's normalized source text and position,
   * which is how --psym names it: a lambda has no name of its own.
   */
  std::vector<std::string> getLambdas();

  /*! \brief Return the parameter declarations of one lambda.
   * \param designation The designation, as getLambdas reports it.
   */
  std::vector<ASTDeclNode *> getLambdaParams(std::string designation);

  /*! \brief The designation of \p lambda: its normalized source text and
   *  position, e.g. "(x) => (x + 1) @4:6". Every view that names a lambda
   *  (--psym, --ptype, --pownership) uses this, so they agree. */
  static std::string designate(ASTLambdaExpr *lambda);

  /*! \brief Return the sum type declaration that owns the given constructor tag.
   * \param tag The constructor name.
   * \return The ASTSumTypeDecl that declares it, or nullptr if not found.
   */
  ASTSumTypeDecl *getConstructorOwner(std::string tag);

  /*! \fn build
   *  \brief Perform symbol analysis and construct symbol table.
   *
   * Errors are reported by raising a SemanticError exception.
   * \param p The AST for the program.
   * \return The symbol table.
   */
  static std::shared_ptr<SymbolTable> build(ASTProgram *p);

  //! Print symbol table contents to output stream
  void print(std::ostream &os);
};
