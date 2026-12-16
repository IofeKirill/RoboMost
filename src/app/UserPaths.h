#pragma once
#include <QString>

namespace studio { namespace UserPaths {
QString rootDirectory();
QString draftDirectory();
bool isDraftProject(const QString &path);
QString programDirectory();
QString openDirectory();
void rememberOpenedFile(const QString &path);
void setProgramDirectory(const QString &path);
QString fieldDirectory();
QString safeFileName(const QString &title);
QString programSuggestion(const QString &name);
void rememberProgramFile(const QString &path);
QString projectSuggestion(const QString &name);
void rememberProjectFile(const QString &path);
bool ensureFieldDirectory(QString *error = nullptr);
bool ownsField(const QString &path);
}}
