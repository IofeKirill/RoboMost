#pragma once

#include <QString>

namespace studio {
// The small EV3 C++ task extension. This is deliberately a lexical extension,
// not a RobotC compiler: normal C++ continues to be checked by the C++ compiler.
class TaskSyntax {
  public:
    // A null result denotes failure; diagnostics refer to the original file.
    // Comments, literals and directives are preserved. Cancellation points are
    // added only when task declarations or the named-task API occur in source.
    static QString prepareText(const QString &source, const QString &filename,
                               QString *error = nullptr);
};
} // namespace studio
