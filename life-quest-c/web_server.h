/*
 * web_server.h - small HTTP server in C for the web demo.
 * Owner: Role 3 (UI/UX and interactive flow)
 *
 * Routes:
 *   GET  /api/options      choices and defaults for the form
 *   GET  /api/users        users saved in user_database.csv
 *   GET  /api/plan?id=N    load saved user N and calculate
 *   POST /api/plan         calculate from a JSON body; "save":true appends
 *                          the user to the database and reads it back first
 *   GET  /api/export?id=N  saved user N as a CSV file (to move computers)
 *   POST /api/import       body = CSV file; adds its users to the database
 *   GET  /anything-else    static files from web/ (safe paths only)
 */
#ifndef WEB_SERVER_H
#define WEB_SERVER_H

/* Serve on port until the process is stopped. public = 0 listens on
 * 127.0.0.1 (this computer only); public = 1 listens on all interfaces,
 * which a hosting service (Render, Railway, Docker) needs.
 * Returns non-zero if the server could not start. */
int web_serve(int port, int public);

#endif
