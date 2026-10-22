#pragma once

#include "ASTDeclNode.h"
#include "ASTProgram.h"
#include "CallGraph.h"
#include "SymbolTable.h"
#include "Unifier.h"
#include <memory>

class ASTExpr;

/*! \class TypeInference
 *  \brief Perform type inference and checking.
 *
 * This class provides the check method to run type inference/checking on a
 * given program.  The inferred types for names declared in the program can then
 * be accessed.
 */
class ASTLambdaExpr;

class TypeInference {
  SymbolTable *symbols;

  // This bridge stores either the monomorphic or polymorphic type inference
  // results
  std::shared_ptr<Unifier> unifier;

  // SOP: every lambda in the program, in source order, for the views.
  std::vector<ASTLambdaExpr *> lambdas;

public:
  /*! \brief Every lambda in the program, in source order. */
  const std::vector<ASTLambdaExpr *> &getLambdas() const { return lambdas; }

  /*! \brief Reject an empty sequence literal whose element type nothing in
   *  its function determines. Not a mismatch: no constraint contradicts, but
   *  none decides either, so the solver accepts and this check must ask. */
  static void checkEmptyLiteralsDetermined(ASTProgram *ast,
                                           TypeInference *types);

  TypeInference(SymbolTable *s, std::shared_ptr<Unifier> u)
      : symbols(s), unifier(u) {}

  /*! \fn run
   *  \brief Generate and solve type constraints and report any errors.
   *
   * Visits the AST generating type constraints for each expression and solves
   * the resulting constraints.   If a term unification error is detected a
   * UnificationError, a subtype of SemanticError, is raised.  If an access
   * to a field whose definition is absent is detected a SemanticError is
   * raised.  If no errors are found, then the inferred types for all symbols
   * are recorded in the symbol table.
   *
   * \sa UnificationError
   * \sa SemanticError
   * \param ast The program AST
   * \param cg The program call graph \param symbols The symbol table
   */
  [[nodiscard]] static std::shared_ptr<TypeInference>
  run(ASTProgram *ast, CallGraph *cg, SymbolTable *symbols);

  /*! \fn getInferredType
   *  \brief Returns the type expression inferred for the given ASTDeclNode.
   *
   * After type checking completes the inferred types can be accessed for
   * declared names. Note that it is possible to declare a variable, but never
   * use it, in which case the inferred type will be a free type variable.  A
   * managed pointer is returned for exactly this case -- when a fresh variable
   * is generated and returned.  In other cases, the resulting type will be
   * shared with those computed during inference -- hence a shared pointer.
   *
   * \sa TopType
   * \sa ASTDeclNode
   * \param node An AST declaration node.
   * \return A shared pointer to the inferred type for the AST node.
   */
  std::shared_ptr<TopType> getInferredType(ASTDeclNode *node);

  /*! \fn getInferredType
   *  \brief Returns the type expression inferred for an expression node.
   *
   * Unlike the declaration overload, this keys directly on the expression's
   * own type variable rather than on a canonical declaration.  It is therefore
   * meaningful only for expression nodes that were assigned a type variable
   * during constraint generation -- notably an `alloc` expression, whose
   * solved type is `own&T`.
   *
   * \param node An AST expression node.
   * \return A shared pointer to the inferred type for the expression.
   */
  std::shared_ptr<TopType> getInferredType(ASTExpr *node);
  /*! \brief Inferred type of an expression, resolving a variable reference to
   *  its declaration in the scope of the given function. */
    std::shared_ptr<TopType> getInferredType(ASTExpr *node, ASTDeclNode *scope);

  /*! \brief Format a sum declaration with its inferred payload types. */
  std::string getInferredTypeDisplay(ASTSumTypeDecl *node);

  //! Print type inference results to output stream
  void print(std::ostream &os);
};
