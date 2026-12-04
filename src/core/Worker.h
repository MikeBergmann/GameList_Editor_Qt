#pragma once

#include <QObject>
#include <QThread>

#include <functional>

// Runs aWork on a new thread, then aDone on aOwner's thread. The thread is aOwner's child and
// deletes itself after aDone. The owner's destructor must make aWork return and wait() on the
// returned thread: a QThread destroyed while running aborts the process.
inline QThread* runOnWorker( QObject* aOwner, std::function<void()> aWork,
                             std::function<void()> aDone )
{
   QThread* thread = QThread::create( std::move( aWork ) );
   thread->setParent( aOwner );
   QObject::connect( thread, &QThread::finished, thread, &QObject::deleteLater );
   QObject::connect( thread, &QThread::finished, aOwner, std::move( aDone ) );
   thread->start();
   return thread;
}
